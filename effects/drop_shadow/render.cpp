// T0-10 MRD Drop Shadow — pad + CPU render (the mandatory reference path).
#include "render.h"

#include <cmath>

#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_drop_shadow {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const ShadowSetup s = DecodeSetup(rec);
    // The shadow reaches offset + blur radius away from content.
    *pad_x = std::abs(s.args.offset_x) + s.radius_x;
    *pad_y = std::abs(s.args.offset_y) + s.radius_y;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    ShadowSetup s = DecodeSetup(rec);
    s.args.origin_x = ctx.origin_x;
    s.args.origin_y = ctx.origin_y;

    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::DropShadowRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), s.args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::DropShadowRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), s.args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::DropShadowRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), s.args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

ShadowSetup DecodeSetup(const aegl::Recipe& rec) {
    using namespace fx_drop_shadow_gen;
    ShadowSetup s;
    // AE angle convention: 0 degrees points up, increasing clockwise, so
    // 135 degrees casts down-right (+x, +y in image space).
    const float rad = (float)rec.v[kParam_Direction] * 0.01745329251994f;
    const float dist = (float)rec.v[kParam_Distance];
    s.args.offset_x = (int)std::lround(std::sin(rad) * dist * rec.dsx);
    s.args.offset_y = (int)std::lround(-std::cos(rad) * dist * rec.dsy);
    const float softness = (float)rec.v[kParam_Softness];
    s.args.softness_x = softness * rec.dsx;
    s.args.softness_y = softness * rec.dsy;
    s.args.opacity = (float)rec.v[kParam_Opacity] / 100.f;
    s.args.shadow_only = rec.v[kParam_ShadowOnly] != 0.0;
    s.radius_x = mrd::BlurSupportRadius(s.args.softness_x, mrd::BlurFilter::Gauss);
    s.radius_y = mrd::BlurSupportRadius(s.args.softness_y, mrd::BlurFilter::Gauss);
    return s;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad,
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
        nullptr,  // bounds-growing: output is NOT clipped to the input
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_drop_shadow
