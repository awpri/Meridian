// T0-04 MRD Film Grain — CPU render (time-varying, frame-relative point op).
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_film_grain {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GrainArgs args = Decode(rec, ctx.origin_x, ctx.origin_y);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::GrainRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::GrainRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::GrainRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

bool TimeVarying(const aegl::Recipe& rec) {
    // Animated grain depends on the frame time -> aegl mixes time into the
    // cache key (GuidMixIn). Static grain caches normally.
    return rec.v[fx_film_grain_gen::kParam_Animated] != 0.0;
}

}  // namespace

mrd::GrainArgs Decode(const aegl::Recipe& rec, int ox, int oy) {
    using namespace fx_film_grain_gen;
    mrd::GrainArgs a;
    a.amount = (float)rec.v[kParam_Amount] / 100.f;
    a.size = (float)rec.v[kParam_Size];
    a.mono = rec.v[kParam_Monochrome] != 0.0;
    const bool animated = rec.v[kParam_Animated] != 0.0;
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973 +
                        (animated ? (int32_t)rec.frame : 0));
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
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
        TimeVarying,
    };
    return h;
}

}  // namespace fx_film_grain
