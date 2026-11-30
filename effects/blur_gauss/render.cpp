// T0-01 MRD Gauss Blur — pad + CPU render (the mandatory reference path).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_blur_gauss {
namespace {

enum Direction { kDirBoth = 1, kDirHorizontal = 2, kDirVertical = 3 };  // popup order

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const BlurSetup s = DecodeSetup(rec);
    *pad_x = s.radius_x;
    *pad_y = s.radius_y;
}

bool ClipToInput(const aegl::Recipe& rec) {
    // Hold Frame keeps the border locked to the layer: sample with the apron,
    // but never declare output beyond the input bounds.
    return (int)rec.v[fx_blur_gauss_gen::kParam_EdgeMode] == (int)mrd::EdgeMode::HoldFrame;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const BlurSetup s = DecodeSetup(rec);

    mrd::BlurArgs args;
    args.width_x = s.width_x;
    args.width_y = s.width_y;
    args.filter = (mrd::BlurFilter)s.filter;
    args.edge = (mrd::EdgeMode)s.edge;
    args.origin_x = ctx.origin_x;
    args.origin_y = ctx.origin_y;

    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::BlurRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::BlurRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::BlurRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

BlurSetup DecodeSetup(const aegl::Recipe& rec) {
    using namespace fx_blur_gauss_gen;
    BlurSetup s;
    const float width = (float)rec.v[kParam_Width];
    const int direction = (int)rec.v[kParam_Direction];
    s.filter = (int)rec.v[kParam_Filter];
    s.edge = (int)rec.v[kParam_EdgeMode];
    // Downsample scaling here is what keeps half/quarter-res previews honest.
    s.width_x = (direction != kDirVertical) ? width * rec.dsx : 0.f;
    s.width_y = (direction != kDirHorizontal) ? width * rec.dsy : 0.f;
    s.radius_x = mrd::BlurSupportRadius(s.width_x, (mrd::BlurFilter)s.filter);
    s.radius_y = mrd::BlurSupportRadius(s.width_y, (mrd::BlurFilter)s.filter);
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

}  // namespace fx_blur_gauss
