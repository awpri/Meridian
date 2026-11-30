// T6-24 MRD Frame Repair — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/flow_effect.h"
#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_frame_repair {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
bool Replace(const aegl::Recipe& rec) { return (int)rec.v[fx_frame_repair_gen::kParam_Mode] == 2; }

// Replace Frames: the run [s, s + n) and the good frames around it (s - 1, s + n).
bool InRun(const aegl::Recipe& rec, long* before, long* after) {
    using namespace fx_frame_repair_gen;
    const long s = std::lround(rec.v[kParam_RepairFrame]);
    const long n = std::min(std::max(std::lround(rec.v[kParam_RepairFrames]), 1L), 12L);
    *before = s - 1;
    *after = s + n;
    return (long)rec.frame >= s && (long)rec.frame < s + n;
}

int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_frame_repair_gen;
    int n = 0;
    (void)max;
    if (Replace(rec)) {
        long b, a;
        if (InRun(rec, &b, &a)) {
            off[n++] = (int)(b - rec.frame);
            off[n++] = (int)(a - rec.frame);
        }
        return n;
    }
    const int r = std::min(std::max((int)std::lround(rec.v[kParam_Reach]), 1), 8);
    const int src = (int)rec.v[kParam_Source];
    if (src != 3) off[n++] = -r;
    if (src != 2) off[n++] = r;
    return n;
}

bool Motion(const aegl::Recipe& rec) {
    using namespace fx_frame_repair_gen;
    return Replace(rec) && rec.v[kParam_MotionCompensated] != 0.0;
}

// Replace Frames with motion needs every frame whole (the match never depends on the ROI).
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    *pad_x = 0;
    *pad_y = 0;
    if (Motion(rec)) aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

bool TimeVarying(const aegl::Recipe& rec) { return Replace(rec); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunFlowTimeCpu(ctx, Decode(rec), DecodeFlow(rec));
}

}  // namespace

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_frame_repair_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    if (Replace(rec)) {
        // The run's frame j of n sits (j + 1) / (n + 1) of the way from the last good frame before it to the
        // first one after: both frames are weighted by that, and slid along the motion when it is on.
        long b, af;
        a.op = mrd::kToSum;
        a.cur_w = 0.f;
        a.norm = 1.f;
        if (a.n != 2 || !InRun(rec, &b, &af)) {
            a.mix = 0.f;  // outside the run (or a missing frame): the frame itself
            a.n = 0;
            return a;
        }
        const float al = (float)((double)((long)rec.frame - b) / (double)(af - b));
        for (int c = 0; c < 4; ++c) {
            a.f[0].w[c] = 1.f - al;
            a.f[1].w[c] = al;
        }
        if (Motion(rec)) {
            a.lens_on = 2;
            for (int k = 0; k < 2; ++k) {
                a.f[k].affine = 1;
                a.f[k].lens = k == 0 ? -al : 1.f - al;
            }
        }
        return a;
    }
    // Selector s = matte luma (0 = keep the current frame, 1 = replace): the
    // current frame has selector 0, the repair frames selector 1 (hat weights).
    a.op = mrd::kToSum;
    a.cur_w = 1.f;
    a.norm = 1.f;
    a.sel_mode = 1;
    const bool inv = rec.v[kParam_InvertMatte] != 0.0;
    a.sel_scale = inv ? -1.f : 1.f;
    a.sel_bias = inv ? 1.f : 0.f;
    const float w = a.n > 0 ? 1.f / (float)a.n : 0.f;
    for (int k = 0; k < a.n; ++k) {
        for (int c = 0; c < 4; ++c) a.f[k].w[c] = w;
        a.f[k].sel = 1.f;
    }
    if (a.n == 0) a.mix = 0.f;
    return a;
}

mrd::FlowArgs DecodeFlow(const aegl::Recipe& rec) {
    using namespace fx_frame_repair_gen;
    mrd::FlowArgs f;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    f.lw = std::max(lw, 1.f);
    f.lh = std::max(lh, 1.f);
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    f.block = std::max(8, ((int)std::lround(rec.v[kParam_BlockSize] * ds) + 2) / 4 * 4);
    f.cr = std::min(std::max((int)std::ceil((rec.v[kParam_SearchRange] * ds - 3.0) / 4.0), 1), mrd::kFlowMaxCoarse);
    return f;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // other frames may show pixels where this one has none
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_frame_repair
