// T7-10 MRD Freeze Frame — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_freeze_frame {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_freeze_frame_gen;
    int n = 0;
    (void)max;
    if ((int)rec.v[kParam_Mode] != 2) {  // Every N Frames: the first frame of this frame's group
        const long src = mrd::TimeHoldEvery(rec.frame, std::lround(rec.v[kParam_FreezeFrames]));
        if (src != rec.frame) off[n++] = (int)(src - rec.frame);
        return n;
    }
    const long f = std::lround(rec.v[kParam_FreezeAt]);
    const bool after = (int)rec.v[kParam_Hold] != 2;
    if ((after && rec.frame > f) || (!after && rec.frame < f)) off[n++] = (int)(f - rec.frame);
    return n;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_freeze_frame_gen;
    (void)rec;
    return true;
}

}  // namespace

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_freeze_frame_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    a.op = mrd::kToSum;
    a.cur_w = 0.f;
    a.norm = 1.f;
    a.mix = a.n > 0 ? 1.f : 0.f;  // no other frame: the current one, untouched
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,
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

}  // namespace fx_freeze_frame
