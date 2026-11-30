// T0-13 MRD Dissolve — CPU render (two-input archetype; the family template).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/transition.h"

namespace fx_dissolve {
namespace {

template <class P>
void Run(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::DissolveArgs args;
    args.mix = (float)rec.v[fx_dissolve_gen::kParam_Progress] / 100.f;
    args.origin_ax = ctx.origin_x;
    args.origin_ay = ctx.origin_y;
    args.origin_bx = ctx.origin2_x;
    args.origin_by = ctx.origin2_y;

    mrd::ConstView<P> b{};  // null view = transparent when no layer connected
    if (ctx.src2) b = aegl::SrcView<P>(ctx.src2);
    mrd::DissolveRender(aegl::SrcView<P>(ctx.src), b, aegl::DstView<P>(ctx.dst), args);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:  Run<mrd::Px8>(ctx, rec); return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:  Run<mrd::Px16>(ctx, rec); return PF_Err_NONE;
        case PF_PixelFormat_ARGB128: Run<mrd::PxF>(ctx, rec); return PF_Err_NONE;
        default: return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr,  // pointwise mix: no apron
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
        nullptr,  // clip_output_to_input (result = union of inputs)
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_dissolve
