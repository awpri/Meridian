// T7-12 MRD Frame Jitter — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_frame_jitter {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_frame_jitter_gen;
    int n = 0;
    (void)max;
    const long hold = std::max(1L, std::lround(rec.v[kParam_Hold]));
    const long beat = (long)std::floor((double)rec.frame / (double)hold);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    if (mrd::Hash01((uint32_t)beat, 11u, seed) >= (float)(rec.v[kParam_Probability] / 100.0)) return 0;
    const int range = std::max(1, (int)std::lround(rec.v[kParam_Range]));
    const long target = beat * hold + (long)std::lround((2.0 * mrd::Hash01((uint32_t)beat, 12u, seed) - 1.0) * range);
    if (target != rec.frame) off[n++] = (int)(target - rec.frame);
    return n;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_frame_jitter_gen;
    (void)rec;
    return true;
}

}  // namespace

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_frame_jitter_gen;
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

}  // namespace fx_frame_jitter
