// T3-18 MRD Vortex — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_vortex {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_vortex_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::VortexWarpRender<mrd::Px8>, mrd::VortexWarpRender<mrd::Px16>,
                            mrd::VortexWarpRender<mrd::PxF>);
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_warp_vortex_gen;
    return rec.v[kParam_TwistSpeed] != 0.0;
}

}  // namespace

mrd::VortexWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_vortex_gen;
    mrd::VortexWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    const double r = rec.v[kParam_Radius] * 0.5 * (rec.dsx + rec.dsy);
    a.inv_radius = r > 1e-3 ? (float)(1.0 / r) : 1000.f;
    a.twist = aegl::WarpRad(rec.v[kParam_Twist] + rec.v[kParam_TwistSpeed] * rec.time_sec);
    a.offset = aegl::WarpRad(rec.v[kParam_AngleOffset]);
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

}  // namespace fx_warp_vortex
