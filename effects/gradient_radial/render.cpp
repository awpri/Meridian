// T0-09 MRD Radial Gradient — CPU render (generator archetype).
#include "render.h"

#include <cmath>

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_gradient_radial {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::RadialGradientArgs args = Decode(rec, ctx.origin_x, ctx.origin_y);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::GradientRadialRender(aegl::SrcView<mrd::Px8>(ctx.src),
                                      aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::GradientRadialRender(aegl::SrcView<mrd::Px16>(ctx.src),
                                      aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::GradientRadialRender(aegl::SrcView<mrd::PxF>(ctx.src),
                                      aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::RadialGradientArgs Decode(const aegl::Recipe& rec, int ox, int oy) {
    using namespace fx_gradient_radial_gen;
    mrd::RadialGradientArgs a;

    // Point params arrive in render-space layer pixels (QA pin: crosshair 1:1).
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];

    // Radius% of the frame's half-diagonal: 100% reaches corners from center.
    float layer_w = (float)rec.ref_width * rec.dsx;
    float layer_h = (float)rec.ref_height * rec.dsy;
    if (layer_w < 1.f || layer_h < 1.f) {
        layer_w = (float)(rec.in_rect.right - rec.in_rect.left);
        layer_h = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    const float half_diag = 0.5f * std::sqrt(layer_w * layer_w + layer_h * layer_h);
    const float radius = ((float)rec.v[kParam_Radius] / 100.f) * half_diag;
    a.inv_radius = 1.f / (radius > 1e-3f ? radius : 1e-3f);

    for (int c = 0; c < 3; ++c) {
        a.inner[c] = rec.col[kParam_InnerColor][c];
        a.outer[c] = rec.col[kParam_OuterColor][c];
    }
    a.falloff = (mrd::GradientFalloff)(int)rec.v[kParam_Falloff];
    a.blend = (float)rec.v[kParam_Blend] / 100.f;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.origin_x = ox;
    a.origin_y = oy;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr,  // generator: no apron
        RenderCpu,
#if MRD_HAS_METAL
        MetalSource(),
        kMetalKernelNames,
        kMetalKernelCount,
        RenderGpu,
#else
        nullptr,
        nullptr,
        0,
        nullptr,
#endif
        nullptr,  // clip_output_to_input
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_gradient_radial
