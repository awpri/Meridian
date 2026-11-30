// T0-08 MRD Threshold — CPU render (point op; the mandatory reference path).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/pointops.h"

namespace fx_threshold {
namespace {

mrd::ThresholdArgs Decode(const aegl::Recipe& rec, int ox, int oy) {
    using namespace fx_threshold_gen;
    mrd::ThresholdArgs a;
    a.level = (float)rec.v[kParam_Level];
    a.softness = (float)rec.v[kParam_Softness];
    a.invert = rec.v[kParam_Invert] != 0.0;
    a.origin_x = ox;
    a.origin_y = oy;
    return a;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::ThresholdArgs args = Decode(rec, ctx.origin_x, ctx.origin_y);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::ThresholdRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::ThresholdRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::ThresholdRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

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
        nullptr,  // no output clipping beyond the point-op default
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_threshold
