// T0-03 MRD Glow — pad + CPU render (the mandatory reference path).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_glow {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const GlowSetup s = DecodeSetup(rec);
    *pad_x = s.radius_x;
    *pad_y = s.radius_y;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    GlowSetup s = DecodeSetup(rec);
    s.args.origin_x = ctx.origin_x;
    s.args.origin_y = ctx.origin_y;

    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::GlowRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), s.args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::GlowRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), s.args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::GlowRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), s.args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

GlowSetup DecodeSetup(const aegl::Recipe& rec) {
    using namespace fx_glow_gen;
    GlowSetup s;
    s.args.threshold = (float)rec.v[kParam_Threshold];
    const float width = (float)rec.v[kParam_Width];
    s.args.width_x = width * rec.dsx;
    s.args.width_y = width * rec.dsy;
    s.args.intensity = (float)rec.v[kParam_Intensity] / 100.f;
    s.args.mode = (mrd::GlowMode)(int)rec.v[kParam_Mode];
    s.radius_x = mrd::BlurSupportRadius(s.args.width_x, mrd::BlurFilter::Gauss);
    s.radius_y = mrd::BlurSupportRadius(s.args.width_y, mrd::BlurFilter::Gauss);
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

}  // namespace fx_glow
