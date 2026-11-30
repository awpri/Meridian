// T7-04 MRD Time Displacement — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_time_displacement {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_time_displacement_gen;
    int n = 0;
    const int m = (int)std::lround(rec.v[kParam_MaxDisplacement]);
    const int na = std::min(std::abs(m), max);
    for (int k = 1; k <= na; ++k) off[n++] = m < 0 ? -k : k;
    return n;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeCpu(ctx, Decode(rec));
}

}  // namespace

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_time_displacement_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    a.op = mrd::kToSum;
    a.cur_w = 1.f;
    a.norm = 1.f;
    a.sel_mode = 1;
    const float na = (float)a.n;
    const bool inv = rec.v[kParam_InvertMap] != 0.0;
    a.sel_scale = inv ? -na : na;
    a.sel_bias = inv ? na : 0.f;
    for (int k = 0; k < a.n; ++k) a.f[k].sel = (float)std::abs(rec.frame_offset[k]);
    if (a.n == 0) a.mix = 0.f;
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_time_displacement
