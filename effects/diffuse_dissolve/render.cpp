// T8-32 MRD Diffuse Dissolve — pad + CPU render.
#include "render.h"

#include <cmath>

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_diffuse_dissolve {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    // Largest offset either side can take (A at p, B at 1-p; max over p).
    const mrd::DiffuseDissolveArgs a = Decode(rec);
    *pad_x = (int)std::ceil(a.amount_x) + 1;
    *pad_y = (int)std::ceil(a.amount_y) + 1;
}

template <class P>
void Run(const aegl::CpuCtx& ctx, mrd::DiffuseDissolveArgs a) {
    a.origin_ax = ctx.origin_x;
    a.origin_ay = ctx.origin_y;
    a.origin_bx = ctx.origin2_x;
    a.origin_by = ctx.origin2_y;
    mrd::ConstView<P> b{};
    if (ctx.src2) b = aegl::SrcView<P>(ctx.src2);
    mrd::DiffuseDissolveRender(aegl::SrcView<P>(ctx.src), b, aegl::DstView<P>(ctx.dst), a);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::DiffuseDissolveArgs a = Decode(rec);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32: Run<mrd::Px8>(ctx, a); return PF_Err_NONE;
        case PF_PixelFormat_ARGB64: Run<mrd::Px16>(ctx, a); return PF_Err_NONE;
        case PF_PixelFormat_ARGB128: Run<mrd::PxF>(ctx, a); return PF_Err_NONE;
        default: return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

bool TimeVarying(const aegl::Recipe& rec) {
    return rec.v[fx_diffuse_dissolve_gen::kParam_Animate] != 0.0;
}

}  // namespace

mrd::DiffuseDissolveArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_diffuse_dissolve_gen;
    mrd::DiffuseDissolveArgs a;
    const float p = (float)rec.v[kParam_Progress] / 100.f;
    a.progress = p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
    const float amount = (float)rec.v[kParam_Amount];
    a.amount_x = amount * (float)rec.v[kParam_ScatterWidth] / 100.f * rec.dsx;
    a.amount_y = amount * (float)rec.v[kParam_ScatterHeight] / 100.f * rec.dsy;
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.salt = seed ^ (rec.v[kParam_Animate] != 0.0 ? (uint32_t)rec.frame * 7919u : 0u);
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // clip_output_to_input — clipping would drop the B side
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_diffuse_dissolve
