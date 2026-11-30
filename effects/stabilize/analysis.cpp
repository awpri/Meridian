// T7-08 MRD Stabilize — Analyze / Reset Analysis buttons, the analysis value, the status line.
//
// The analysis itself (measurement, solve, serialized form, validity key, signatures, path read-back) is mrd_core
// (mrd/stabanalyze.h, stabsolve.h, stabcache.h); the host side (the hidden arbitrary-data param that holds the bytes,
// the button routing, the checkouts, the progress bar) is aegl (aegl/analysis.h). This file is the glue between them
// and the effect's params:
//   Analyze        (UI thread) walks the layer's own duration once: each frame is checked out through the host at FULL
//                  resolution, reduced to a luma plane (what the matcher reads of a pixel) and a signature, and measured
//                  against the 8 frames before it with the engine the live render uses; the poses are solved once and
//                  stored as the AnalysisData param's new value (undoable), Motion Source switches to Analyzed.
//                  Nothing is stored when the user cancels or the host fails.
//   Reset Analysis (UI thread) stores the empty analysis.
//   prepare        (PreRender, any render thread) reads the same value the Effect Controls show (a checkout of the param);
//                  when Motion Source is Analyzed and the analysis serves this frame it computes the frame's path from
//                  the stored poses (the live path's weights, Correction and Max Correction) into the Recipe.
//   status         (UI thread) the one-line state shown in the disabled status button's row name.
// A missing, stale, out-of-range or damaged analysis never errors: that frame renders Live.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#endif

#include "aegl/analysis.h"
#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/stabanalyze.h"
#include "mrd/stabcache.h"
#include "render.h"

namespace fx_stabilize {
namespace {

using namespace fx_stabilize_gen;

bool AnalyzedSource(const aegl::Recipe& rec) { return (int)rec.v[kParam_MotionSource] == 2; }

// Search Range as the measurement uses it (full-resolution px, an integer radius).
int SearchRadius(const aegl::Recipe& rec) {
    return std::min(std::max((int)std::ceil(std::max(rec.v[kParam_SearchRange], 0.0) - 1e-6), 1), mrd::kStabMaxRadius);
}

// What makes two analyses interchangeable (mrd::StabCacheKey): the measurement's settings, the layer's full-resolution
// size and the time base. The same from the UI thread's recipe and from a render's (in_data->width / height / time_*).
uint64_t Key(const aegl::Recipe& rec) {
    mrd::StabCacheKeyIn k;
    k.search_range = SearchRadius(rec);
    k.gx = GridX(rec);
    k.gy = GridY(rec);
    k.subpixel = rec.v[kParam_Subpixel] != 0.0 ? 1 : 0;
    k.layer_w = (int)rec.ref_width;
    k.layer_h = (int)rec.ref_height;
    k.time_step = (int)rec.time_step;
    k.time_scale = (uint32_t)rec.time_scale;
    return mrd::StabCacheKey(k);
}

// How far the smoothing window reaches either side of a frame (Window: Past Only has no future).
void Reach(const aegl::Recipe& rec, int* back, int* fwd) {
    int off[mrd::kTimeMaxFrames];
    const int n = Neighbors(rec, off, mrd::kTimeMaxFrames);
    *back = 0;
    *fwd = 0;
    for (int k = 0; k < n; ++k) {
        if (off[k] < 0) *back = std::max(*back, -off[k]);
        if (off[k] > 0) *fwd = std::max(*fwd, off[k]);
    }
}

// ------------------------------------------------------------------ hooks: the value + the render side

size_t MakeEmpty(unsigned char* out, size_t cap) {
    std::vector<uint8_t> e;
    mrd::StabCacheEmpty(&e);
    if (e.size() > cap) return 0;
    std::memcpy(out, e.data(), e.size());
    return e.size();
}

// Bytes read back from a project file: the whole check (checksums, values), once.
bool Keep(aegl::AnalysisBlob b) { return mrd::StabCacheKeep(mrd::StabCacheOpen(b.data, b.size, true, nullptr)); }

// PreRender: pure; the blob is the host's value (locked for this call) and nothing of it outlives the call.
void Prepare(aegl::Recipe& rec, aegl::AnalysisBlob blob) {
    rec.an_state = kAnLive;
    rec.an_guid = 0;
    if (!AnalyzedSource(rec)) return;  // Live: the frame depends on nothing in the analysis
    mrd::StabCacheView v;
    // The header only: the bytes were verified when they entered (the Analyze that made them, or the project load), and
    // every record read below is checked again.
    if (mrd::StabCacheOpen(blob.data, blob.size, false, &v) != mrd::StabCacheStatus::Ok) {
        rec.an_state = kAnMissing;
        return;
    }
    if (!mrd::StabCacheUsable(v, Key(rec), MotionMode(rec))) {
        rec.an_state = kAnStale;
        return;
    }
    int off[mrd::kTimeMaxFrames];
    const int n = Neighbors(rec, off, mrd::kTimeMaxFrames);
    mrd::StabArgs a = Settings(rec);
    Weights(rec, off, n, &a);
    mrd::StabPathQuery q;
    q.frame = (int)rec.frame;
    q.off = off;
    q.ds = 0.5f * (rec.dsx + rec.dsy);
    q.total_frames = (int)rec.total_frames;
    float mx = 0.f, my = 0.f, A = 0.f, B = 0.f;
    uint8_t sig[mrd::kStabSigBytes];
    if (!mrd::StabAnalyzedPath(v, q, a, &mx, &my, &A, &B, sig)) {
        rec.an_state = kAnRange;
        return;
    }
    rec.an[0] = mx;
    rec.an[1] = my;
    rec.an[2] = A;
    rec.an[3] = B;
    std::memcpy(rec.an_bytes, sig, sizeof sig);
    rec.an_state = kAnActive;
    rec.an_guid = ((unsigned long long)v.payload_crc << 32) | (unsigned long long)(uint32_t)v.key;  // which analysis
}

// ------------------------------------------------------------------ hooks: UI thread

void Status(const aegl::Recipe& rec, aegl::AnalysisBlob blob, char* out, size_t cap) {
    mrd::StabCacheView v;
    const mrd::StabCacheStatus st = mrd::StabCacheOpen(blob.data, blob.size, false, &v);
    const bool ok = st == mrd::StabCacheStatus::Ok;
    int back = 0, fwd = 0;
    Reach(rec, &back, &fwd);
    mrd::StabCacheStatusText(st, v, ok && mrd::StabCacheUsable(v, Key(rec), MotionMode(rec)), AnalyzedSource(rec),
                             ok && mrd::StabCacheServes(v, (int)rec.frame, back, fwd, (int)rec.total_frames), out,
                             cap);  // <= 30 characters (AE: a name is 31)
}

// The analysis' parallel-for: a frame's several strides are independent measurements. mrd_core owns no threads.
#if defined(__APPLE__)
struct ParCtx {
    void (*job)(int, void*);
    void* ctx;
};
void ParTrampoline(void* c, size_t i) {
    const ParCtx* p = static_cast<const ParCtx*>(c);
    p->job((int)i, p->ctx);
}
void Parallel(int count, void (*job)(int, void*), void* ctx) {
    ParCtx p = {job, ctx};
    dispatch_apply_f((size_t)count, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), &p, ParTrampoline);
}
mrd::StabParallelFn ParallelFn() { return Parallel; }
#else
mrd::StabParallelFn ParallelFn() { return nullptr; }
#endif

// One frame's luma plane (the matcher's whole view of a pixel) from the checked-out world, in its pixel depth.
bool FramePlane(const aegl::AnalysisFrame& f, int lw, int lh, std::vector<uint8_t>* plane) {
    const PF_EffectWorld* w = f.world();
    if (!w || w->width != lw || w->height != lh) return false;  // no pixels, or not the layer (a size change under us)
    plane->resize((size_t)lw * (size_t)lh);
    switch (f.format()) {
        case PF_PixelFormat_ARGB32:
            mrd::StabQPlane<mrd::Px8>(aegl::SrcView<mrd::Px8>(w), lw, lh, 0, 0, plane->data(), lw);
            return true;
        case PF_PixelFormat_ARGB64:
            mrd::StabQPlane<mrd::Px16>(aegl::SrcView<mrd::Px16>(w), lw, lh, 0, 0, plane->data(), lw);
            return true;
        case PF_PixelFormat_ARGB128:
            mrd::StabQPlane<mrd::PxF>(aegl::SrcView<mrd::PxF>(w), lw, lh, 0, 0, plane->data(), lw);
            return true;
        default:
            return false;
    }
}

constexpr const char* kMsgPrefix = "MRD Stabilize: ";

void Say(aegl::AnalysisUi& ui, const char* text) {
    char msg[256];
    std::snprintf(msg, sizeof msg, "%s%s", kMsgPrefix, text);
    aegl::AnalysisMessage(ui, msg);
}

PF_Err Analyze(aegl::AnalysisUi& ui) {
    const aegl::Recipe& rec = ui.rec;
    // What the analysis needs the host to say. A refusal changes nothing (the previous analysis, if any, stays).
    if (rec.time_step <= 0 || rec.time_scale == 0 || rec.total_frames <= 0) {
        Say(ui, "cannot analyze here: After Effects did not report this layer's frame rate or length.");
        return PF_Err_NONE;
    }
    if (std::fabs(rec.dsx - 1.f) > 1e-6f || std::fabs(rec.dsy - 1.f) > 1e-6f) {
        // Full resolution only: the first prototype analyzed at half resolution and a review found its poses 0.15 px
        // coarser; the stored poses are in full-resolution px (a render at any resolution scales them).
        Say(ui, "the composition is not at Full resolution. Set its Resolution to Full and press Analyze again.");
        return PF_Err_NONE;
    }
    const int lw = (int)rec.ref_width, lh = (int)rec.ref_height;
    if (lw < 16 || lh < 16) {
        Say(ui, "cannot analyze here: After Effects did not report the layer's size, or it is too small to match.");
        return PF_Err_NONE;
    }
    if (rec.total_frames < 2) {
        Say(ui, "nothing to analyze: the layer is a single frame.");
        return PF_Err_NONE;
    }
    // The range: the layer's own duration (the comp's work area is not available from this selector: aegl/analysis.h),
    // at most kStabCacheMaxFrames frames; a longer layer is analyzed in the window of that many frames around the
    // current frame (frames outside it render Live).
    const int total = (int)rec.total_frames;
    int first = 0, count = 0;
    mrd::StabAnalysisRange(total, (int)rec.frame, &first, &count);

    mrd::StabAnalyzerConfig cfg;
    cfg.lw = lw;
    cfg.lh = lh;
    cfg.search_range = SearchRadius(rec);
    cfg.gx = GridX(rec);
    cfg.gy = GridY(rec);
    cfg.subpixel = rec.v[kParam_Subpixel] != 0.0 ? 1 : 0;
    cfg.motion = MotionMode(rec);
    cfg.parallel = ParallelFn();
    mrd::StabAnalyzer analyzer(cfg);

    std::vector<uint8_t> plane;
    int missing = 0;
    for (int i = 0; i < count; ++i) {
        if (aegl::AnalysisProgress(ui, i, count)) return PF_Err_NONE;  // the user cancelled: nothing is stored
        const long long t = (long long)(first + i) * (long long)rec.time_step;  // 64-bit: frame x time_step
        if (t > 2147483647ll) {
            Say(ui, "the layer is too long for After Effects' time units at this frame rate.");
            return PF_Err_NONE;
        }
        aegl::AnalysisFrame fr(ui, (A_long)t);  // checked in when it leaves scope, whatever happens below
        if (fr.err() == PF_Interrupt_CANCEL) return PF_Err_NONE;
        if (fr.err()) {
            char msg[128];
            std::snprintf(msg, sizeof msg, "the analysis stopped at frame %d (After Effects returned error %d). Nothing was stored.",
                          first + i, (int)fr.err());
            Say(ui, msg);
            return PF_Err_NONE;
        }
        uint8_t sig[mrd::kStabSigBytes] = {};
        if (FramePlane(fr, lw, lh, &plane)) {
            const mrd::ConstView<mrd::PxQ> pv{reinterpret_cast<const mrd::PxQ*>(plane.data()), lw, lh, (std::ptrdiff_t)lw};
            mrd::StabSigCompute(pv, lw, lh, 0, 0, sig);
            analyzer.Add(plane.data(), lw, sig);
        } else {
            ++missing;
            analyzer.Add(nullptr, 0, sig);  // a frame without pixels: carried between the ones that have them
        }
    }
    if (missing == count) {
        Say(ui, "the layer has no pixels to analyze.");
        return PF_Err_NONE;
    }
    mrd::StabCache cache;
    mrd::StabAnalysisStats st;
    analyzer.Finish(&cache, &st);
    cache.key = Key(rec);
    cache.first_frame = first;
    cache.time_step = (int32_t)rec.time_step;
    cache.time_scale = (uint32_t)rec.time_scale;
    cache.layer_w = lw;
    cache.layer_h = lh;
    std::vector<uint8_t> bytes;
    mrd::StabCacheSerialize(cache, &bytes);
    if (aegl::AnalysisStore(ui, bytes.data(), bytes.size()) != PF_Err_NONE) {
        Say(ui, "could not keep the analysis (out of memory).");
        return PF_Err_NONE;
    }
    // The user asked for this analysis: use it (Live -> Analyzed); they can switch back at any time.
    aegl::AnalysisSetPopup(ui, kParam_MotionSource, 2);
    aegl::AnalysisRefreshStatus(ui);
    // Honest about footage that cannot be measured (the status line gives the count): most frames weak = it will do little.
    if (st.weak * 2 >= st.frames) {
        Say(ui, "most of this footage has too little texture, contrast or sharpness to measure reliably. The analysis is "
                "stored, but it will do little: the frames it could not measure follow the line between the ones it could.");
    } else if (total > count) {
        char msg[200];
        std::snprintf(msg, sizeof msg,
                      "the layer is longer than %d frames: frames %d to %d (around the current one) were analyzed. Other "
                      "frames render Live.",
                      mrd::kStabCacheMaxFrames, first, first + count - 1);
        Say(ui, msg);
    }
    return PF_Err_NONE;
}

PF_Err Reset(aegl::AnalysisUi& ui) {
    std::vector<uint8_t> e;
    mrd::StabCacheEmpty(&e);
    const PF_Err err = aegl::AnalysisStore(ui, e.data(), e.size());
    if (!err) aegl::AnalysisRefreshStatus(ui);
    return err;
}

PF_Err UserChanged(aegl::AnalysisUi& ui) {
    if (ui.param_index == kParam_Analyze) return Analyze(ui);
    if (ui.param_index == kParam_ResetAnalysis) return Reset(ui);
    return PF_Err_NONE;
}

// Function pointers only: constant-initialized, read-only (thread-safety scan: a `k...` constant).
constexpr aegl::AnalysisHooks kAnalysisHooks = {
    MakeEmpty, Keep, Prepare, UserChanged, Status,
    mrd::kStabCacheHeaderBytes + (size_t)mrd::kStabCacheMaxFrames * mrd::kStabCacheRecordBytes};

}  // namespace

const aegl::AnalysisHooks& Analysis() { return kAnalysisHooks; }

}  // namespace fx_stabilize
