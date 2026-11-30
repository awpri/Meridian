// T0-05 MRD Vignette — CPU render (frame-relative point op).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_vignette {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::VignetteArgs args = Decode(rec, ctx.origin_x, ctx.origin_y);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::VignetteRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::VignetteRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::VignetteRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::VignetteArgs Decode(const aegl::Recipe& rec, int ox, int oy) {
    using namespace fx_vignette_gen;
    // Field is fitted to the LAYER frame: ref dims are full-res per the SDK
    // header ("without DSF"), so scale into render space. Fall back to the
    // checked-out rect if the host reports zero (defensive).
    float layer_w = (float)rec.ref_width * rec.dsx;
    float layer_h = (float)rec.ref_height * rec.dsy;
    if (layer_w < 1.f || layer_h < 1.f) {
        layer_w = (float)(rec.in_rect.right - rec.in_rect.left);
        layer_h = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    mrd::VignetteArgs a = mrd::MakeVignette(layer_w, layer_h,
                                            (float)rec.v[kParam_Size] / 100.f,
                                            (float)rec.v[kParam_Feather] / 100.f,
                                            (float)rec.v[kParam_Amount] / 100.f,
                                            (float)rec.v[kParam_Roundness] / 100.f);
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.origin_x = ox;
    a.origin_y = oy;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr,  // point op: no apron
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

}  // namespace fx_vignette
