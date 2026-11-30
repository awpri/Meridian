// T3-37 MRD Fly's Eye Circles — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_flyeye_circles {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_flyeye_circles_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::FlyEyeRender<mrd::Px8>, mrd::FlyEyeRender<mrd::Px16>,
                            mrd::FlyEyeRender<mrd::PxF>);
}

}  // namespace

mrd::FlyEyeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_flyeye_circles_gen;
    mrd::FlyEyeArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.mode = 3;
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    a.cw = (float)((rec.v[kParam_CellSize] < 2.0 ? 2.0 : rec.v[kParam_CellSize]) * ds);
    a.ch = a.cw;
    const double z = rec.v[kParam_LensZoom] / 100.0;
    a.inv_zoom = (float)(1.0 / (z < 0.01 ? 0.01 : z));
    a.follow = (float)(rec.v[kParam_Follow] / 100.0);
    a.in_x = (float)rec.v[kParam_SourceCenter];
    a.in_y = (float)rec.v2[kParam_SourceCenter];
    a.radius = (float)(rec.v[kParam_CircleSize] / 100.0 * 0.5);
    a.background = (int)rec.v[kParam_Background];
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

}  // namespace fx_flyeye_circles
