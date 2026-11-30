// T0-06 MRD Color Tune — CPU render (point op; the mandatory reference path).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_color_tune {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::ColorTuneArgs args = Decode(rec, ctx.origin_x, ctx.origin_y);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::ColorTuneRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::ColorTuneRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::ColorTuneRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::ColorTuneArgs Decode(const aegl::Recipe& rec, int ox, int oy) {
    using namespace fx_color_tune_gen;
    mrd::ColorTuneArgs a = mrd::MakeColorTune((float)rec.v[kParam_Hue],
                                              (float)rec.v[kParam_Saturation] / 100.f,
                                              (float)rec.v[kParam_Brightness] / 100.f,
                                              (float)rec.v[kParam_Contrast] / 100.f);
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

}  // namespace fx_color_tune
