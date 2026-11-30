// T3-17 MRD Transform Warp — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_transform {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_transform_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::TransformWarpRender<mrd::Px8>, mrd::TransformWarpRender<mrd::Px16>,
                            mrd::TransformWarpRender<mrd::PxF>);
}

}  // namespace

mrd::TransformWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_transform_gen;
    mrd::TransformWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.ax = (float)rec.v[kParam_Anchor];
    a.ay = (float)rec.v2[kParam_Anchor];
    a.px = (float)rec.v[kParam_Position];
    a.py = (float)rec.v2[kParam_Position];
    // Forward F = R * K * S (y-down: positive rotation is clockwise on screen);
    // the per-pixel map uses M = F^-1.
    const double s = rec.v[kParam_Scale] / 100.0;
    const double sx = s * rec.v[kParam_ScaleWidth] / 100.0;
    const double sy = s * rec.v[kParam_ScaleHeight] / 100.0;
    const double th = rec.v[kParam_Rotation] * 0.017453292519943295;
    const double k = std::tan(rec.v[kParam_Skew] * 0.017453292519943295);
    const double cs = std::cos(th), sn = std::sin(th);
    const double f00 = cs * sx, f01 = (cs * k - sn) * sy;
    const double f10 = sn * sx, f11 = (sn * k + cs) * sy;
    const double det = f00 * f11 - f01 * f10;
    if (std::fabs(det) > 1e-12) {
        a.m00 = (float)(f11 / det);
        a.m01 = (float)(-f01 / det);
        a.m10 = (float)(-f10 / det);
        a.m11 = (float)(f00 / det);
    } else {
        a.m00 = a.m01 = a.m10 = a.m11 = 0.f;
    }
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_warp_transform
