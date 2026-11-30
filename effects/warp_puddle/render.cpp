// T3-14 MRD Puddle — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_puddle {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_puddle_gen;
    const float amp = (float)rec.v[kParam_Amplitude];
    aegl::WarpBoundedPad(rec, amp * rec.dsx, amp * rec.dsy, rec.v[kParam_Edges], pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::PuddleWarpRender<mrd::Px8>, mrd::PuddleWarpRender<mrd::Px16>,
                            mrd::PuddleWarpRender<mrd::PxF>);
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_warp_puddle_gen;
    return rec.v[kParam_PhaseSpeed] != 0.0;
}

}  // namespace

mrd::PuddleWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_puddle_gen;
    mrd::PuddleWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    a.dsx = rec.dsx > 0.f ? rec.dsx : 1.f;
    a.dsy = rec.dsy > 0.f ? rec.dsy : 1.f;
    a.inv_dsx = 1.f / a.dsx;
    a.inv_dsy = 1.f / a.dsy;
    a.amp = (float)rec.v[kParam_Amplitude];
    const double wl = rec.v[kParam_Wavelength] < 2.0 ? 2.0 : rec.v[kParam_Wavelength];
    a.k = (float)(6.283185307179586 / wl);
    a.phase = aegl::WarpRad(rec.v[kParam_Phase] + rec.v[kParam_PhaseSpeed] * rec.time_sec);
    a.r_in = (float)rec.v[kParam_InnerRadius];
    a.soft_in = (float)rec.v[kParam_InnerSoftness];
    a.r_out = (float)rec.v[kParam_OuterRadius];
    a.soft_out = (float)rec.v[kParam_OuterSoftness];
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        aegl::WarpClip,  // warps never grow the layer
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_warp_puddle
