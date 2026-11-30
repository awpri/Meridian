// mrd_core: the Stabilize analysis pass (see mrd/stabanalyze.h).
#include "mrd/stabanalyze.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mrd {
namespace {

double Smooth(double e0, double e1, double x) {
    double k = (x - e0) / (e1 - e0);
    k = k < 0.0 ? 0.0 : (k > 1.0 ? 1.0 : k);
    return k * k * (3.0 - 2.0 * k);
}

// How far a match's own statistics let its information count (see the header). Calibrated on synthetic footage from
// clean to noise-only, smooth and sharp: of the matches with basin < 0.10 (a smooth basin around the minimum) 81 - 100 %
// were within half a pixel of the truth, of those with a sharp, significant minimum (z > 6.5, basin < 0.3) 91 - 100 %;
// of the rest 0 - 15 %.
double Gate(const StabInfo& i) {
    const double smooth_basin = 1.0 - Smooth(0.10, 0.20, (double)i.basin);
    const double sharp_peak = Smooth(4.0, 6.5, (double)i.z) * (1.0 - Smooth(0.30, 0.55, (double)i.basin));
    double g = smooth_basin > sharp_peak ? smooth_basin : sharp_peak;
    const double contrast = (double)(i.std_cur < i.std_f ? i.std_cur : i.std_f);  // a flat or black frame has nothing to match
    return g * Smooth(0.3, 1.0, contrast);
}

struct Task {
    const uint8_t* from = nullptr;  // the earlier frame's plane (the "current" of the match)
    const uint8_t* to = nullptr;    // the later frame's plane
    const StabArgs* args = nullptr;
    int lw = 0, lh = 0;
    StabMotion motion;
    StabInfo info;
    bool done = false;
};

void RunTask(int index, void* ctx) {
    Task* t = static_cast<Task*>(ctx) + index;
    if (!t->from || !t->to) return;
    const ConstView<PxQ> cur{reinterpret_cast<const PxQ*>(t->from), t->lw, t->lh, (std::ptrdiff_t)t->lw};
    const ConstView<PxQ> frm{reinterpret_cast<const PxQ*>(t->to), t->lw, t->lh, (std::ptrdiff_t)t->lw};
    t->motion = StabMeasure(cur, frm, *t->args, 0, 0, 0, 0, &t->info);
    t->done = true;
}

}  // namespace

StabAnalyzer::StabAnalyzer(const StabAnalyzerConfig& cfg) : c_(cfg) {
    c_.n_strides = std::max(0, std::min(c_.n_strides, kStabMaxStrides));
    span_ = 1;
    for (int k = 0; k < c_.n_strides; ++k) {
        if (c_.strides[k] < 1) c_.strides[k] = 1;
        span_ = std::max(span_, c_.strides[k]);
    }
    ring_.assign((size_t)span_ + 1, std::vector<uint8_t>());
    present_.assign((size_t)span_ + 1, 0);
}

void StabAnalyzer::Add(const uint8_t* plane, std::ptrdiff_t rowbytes, const uint8_t sig[kStabSigBytes]) {
    const int i = frames();
    sig_.emplace_back(sig, sig + kStabSigBytes);
    const size_t slot = (size_t)i % ((size_t)span_ + 1);
    present_[slot] = plane != nullptr ? 1 : 0;
    if (plane) {
        std::vector<uint8_t>& dst = ring_[slot];
        dst.resize((size_t)c_.lw * (size_t)c_.lh);
        for (int y = 0; y < c_.lh; ++y) std::memcpy(dst.data() + (size_t)y * c_.lw, plane + (std::ptrdiff_t)y * rowbytes, (size_t)c_.lw);
    }
    if (!plane || c_.lw <= 0 || c_.lh <= 0) return;

    StabArgs a;
    a.r = c_.search_range;
    a.gx = c_.gx;
    a.gy = c_.gy;
    a.subpixel = c_.subpixel;
    a.motion = c_.motion == 2 ? 2 : 1;
    a.lw = c_.lw;
    a.lh = c_.lh;
    Task tasks[kStabMaxStrides];
    int count = 0, order[kStabMaxStrides];
    for (int k = 0; k < c_.n_strides; ++k) {
        const int s = c_.strides[k];
        if (i - s < 0) continue;
        bool dup = false;
        for (int q = 0; q < k; ++q) dup = dup || c_.strides[q] == s;
        if (dup) continue;
        const size_t pslot = (size_t)(i - s) % ((size_t)span_ + 1);
        if (!present_[pslot]) continue;
        Task& t = tasks[count];
        t.from = ring_[pslot].data();
        t.to = ring_[slot].data();
        t.args = &a;
        t.lw = c_.lw;
        t.lh = c_.lh;
        order[count] = s;
        ++count;
    }
    if (count == 0) return;
    if (c_.parallel && count > 1) {
        c_.parallel(count, RunTask, tasks);
    } else {
        for (int k = 0; k < count; ++k) RunTask(k, tasks);
    }
    const double floor_px = c_.sigma_floor > 0.0 ? c_.sigma_floor : 0.1;
    const double quant = c_.subpixel != 0 ? 0.0 : 1.0 / 12.0;  // integer-only estimates carry their rounding
    const double floor2 = floor_px * floor_px + quant;
    for (int k = 0; k < count; ++k) {  // in stride order: the result does not depend on the thread schedule
        const Task& t = tasks[k];
        if (!t.done) continue;
        const double gate = Gate(t.info);
        double xx, xy, yy;
        StabInfoFloor(t.info.jxx, t.info.jxy, t.info.jyy, std::sqrt(floor2), &xx, &xy, &yy);
        StabPair p;
        p.f = i - order[k];
        p.g = i;
        p.dx = (double)t.motion.dx;
        p.dy = (double)t.motion.dy;
        p.ta = (double)t.motion.ta;
        p.tb = (double)t.motion.tb;
        p.jxx = gate * xx;
        p.jxy = gate * xy;
        p.jyy = gate * yy;
        p.wturn = 0.5 * (p.jxx + p.jyy);
        pairs_.push_back(p);
    }
}

void StabAnalyzer::Finish(StabCache* out, StabAnalysisStats* stats) {
    const int n = frames();
    std::vector<StabPose> poses;
    StabSolveStats ss;
    StabSolvePath(n, pairs_.data(), pairs_.size(), c_.motion == 2 ? 2 : 1, &poses, &ss);
    out->frames.assign((size_t)n, StabCacheFrame());
    out->motion = c_.motion == 2 ? 2u : 1u;
    uint32_t weak = 0;
    for (int i = 0; i < n; ++i) {
        StabCacheFrame& f = out->frames[(size_t)i];
        const StabPose& q = poses[(size_t)i];
        f.ex = (float)q.ex;
        f.ey = (float)q.ey;
        f.a = c_.motion == 2 ? (float)q.a : 0.f;
        f.b = c_.motion == 2 ? (float)q.b : 0.f;
        std::memcpy(f.sig, sig_[(size_t)i].data(), kStabSigBytes);
        if (q.precision < kStabWeakPrecision) ++weak;
    }
    out->weak = weak;
    if (stats) {
        stats->frames = n;
        stats->pairs = (int)pairs_.size();
        stats->downweighted = ss.downweighted;
        stats->weak = (int)weak;
        stats->rms_px = ss.rms_px;
    }
}

}  // namespace mrd
