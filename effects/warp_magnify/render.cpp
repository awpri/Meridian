// T3-11 MRD Magnify — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_magnify {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_magnify_gen;
    // Inside the lens |src - dst| <= radius * max(1, 1/mag - 1).
    const double mag = rec.v[kParam_Magnification] / 100.0;
    const double f = mag > 0.5 ? 1.0 : 1.0 / (mag < 0.01 ? 0.01 : mag) - 1.0;
    const double r = rec.v[kParam_Radius] * f;
    aegl::WarpBoundedPad(rec, (float)(r * rec.v[kParam_LensWidth] / 100.0 * rec.dsx),
                         (float)(r * rec.v[kParam_LensHeight] / 100.0 * rec.dsy),
                         rec.v[kParam_Edges], pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::MagnifyWarpRender<mrd::Px8>, mrd::MagnifyWarpRender<mrd::Px16>,
                            mrd::MagnifyWarpRender<mrd::PxF>);
}

}  // namespace

mrd::MagnifyWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_magnify_gen;
    mrd::MagnifyWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    const double r = rec.v[kParam_Radius];
    const double rx = r * rec.v[kParam_LensWidth] / 100.0 * rec.dsx;
    const double ry = r * rec.v[kParam_LensHeight] / 100.0 * rec.dsy;
    a.inv_rx = rx > 1e-3 ? (float)(1.0 / rx) : 1000.f;
    a.inv_ry = ry > 1e-3 ? (float)(1.0 / ry) : 1000.f;
    const double mag = rec.v[kParam_Magnification] / 100.0;
    a.inv_mag = (float)(1.0 / (mag < 0.01 ? 0.01 : mag));
    a.soft = (float)(rec.v[kParam_Softness] / 100.0);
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

}  // namespace fx_warp_magnify
