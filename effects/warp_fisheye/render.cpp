// T3-10 MRD Fisheye — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_fisheye {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_fisheye_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::FisheyeWarpRender<mrd::Px8>, mrd::FisheyeWarpRender<mrd::Px16>,
                            mrd::FisheyeWarpRender<mrd::PxF>);
}

}  // namespace

mrd::FisheyeWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_fisheye_gen;
    mrd::FisheyeWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    float fw, fh;
    aegl::WarpLayerDims(rec, &fw, &fh);
    const double r = rec.v[kParam_Radius] / 100.0 * 0.5 * std::sqrt((double)fw * fw + (double)fh * fh);
    a.inv_radius = r > 1e-3 ? (float)(1.0 / r) : 1000.f;
    // Amount -100..100 -> exponent 1/3..3 (1 = identity).
    const double amt = rec.v[kParam_Amount] / 100.0;
    a.expo = (float)(amt >= 0.0 ? 1.0 + 2.0 * amt : 1.0 / (1.0 - 2.0 * amt));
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

}  // namespace fx_warp_fisheye
