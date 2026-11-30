// T0-02 MRD Sharpen — pad + CPU render (the mandatory reference path).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/sharpen.h"

namespace fx_sharpen {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const SharpenSetup s = DecodeSetup(rec);
    *pad_x = s.radius_x;
    *pad_y = s.radius_y;
}

bool ClipToInput(const aegl::Recipe&) {
    return true;  // sharpen samples an apron but never grows the layer
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const SharpenSetup s = DecodeSetup(rec);

    mrd::SharpenArgs args;
    args.amount = s.amount;
    args.width_x = s.width_x;
    args.width_y = s.width_y;
    args.origin_x = ctx.origin_x;
    args.origin_y = ctx.origin_y;

    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::SharpenRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::SharpenRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::SharpenRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

SharpenSetup DecodeSetup(const aegl::Recipe& rec) {
    using namespace fx_sharpen_gen;
    SharpenSetup s;
    s.amount = (float)rec.v[kParam_Amount] / 100.f;
    const float radius = (float)rec.v[kParam_Radius];
    s.width_x = radius * rec.dsx;
    s.width_y = radius * rec.dsy;
    s.radius_x = mrd::BlurSupportRadius(s.width_x, mrd::BlurFilter::Gauss);
    s.radius_y = mrd::BlurSupportRadius(s.width_y, mrd::BlurFilter::Gauss);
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
        ClipToInput,
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_sharpen
