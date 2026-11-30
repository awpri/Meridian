// T3-13 MRD Polar Warp — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_polar {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_polar_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::PolarWarpRender<mrd::Px8>, mrd::PolarWarpRender<mrd::Px16>,
                            mrd::PolarWarpRender<mrd::PxF>);
}

}  // namespace

mrd::PolarWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_polar_gen;
    mrd::PolarWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.mode = (int)rec.v[kParam_Mode];
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    float fw, fh;
    aegl::WarpLayerDims(rec, &fw, &fh);
    a.fw = fw;
    a.fh = fh;
    const float half = 0.5f * (fw < fh ? fw : fh);
    a.r_in = (float)rec.v[kParam_InnerRadius] / 100.f * half;
    a.r_out = (float)rec.v[kParam_OuterRadius] / 100.f * half;
    if (a.r_out < a.r_in + 1.f) a.r_out = a.r_in + 1.f;
    a.angle = aegl::WarpRad(rec.v[kParam_Angle]);
    a.repeats = (float)std::floor(rec.v[kParam_Repeats] + 0.5);
    if (a.repeats < 1.f) a.repeats = 1.f;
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

}  // namespace fx_warp_polar
