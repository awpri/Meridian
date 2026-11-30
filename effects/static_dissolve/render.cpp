// T8-51 MRD Static Dissolve — CPU render.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_static_dissolve {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::StaticDissolveRender<mrd::Px8>,
                            mrd::StaticDissolveRender<mrd::Px16>,
                            mrd::StaticDissolveRender<mrd::PxF>);
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_static_dissolve_gen;
    return (rec.v[kParam_AnimateStatic] != 0.0 && rec.v[kParam_StaticAmount] > 0.0) ||
           rec.v[kParam_Shimmer] != 0.0;
}

}  // namespace

mrd::StaticDissolveArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_static_dissolve_gen;
    mrd::StaticDissolveArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness], false);
    a.style = (int)rec.v[kParam_Style];
    a.size = (float)rec.v[kParam_SpeckleSize];
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    const uint32_t frame = (uint32_t)rec.frame * 7919u;
    a.salt = seed ^ (rec.v[kParam_Shimmer] != 0.0 ? frame : 0u);
    a.static_salt = (seed ^ 0xA511E9B3u) + (rec.v[kParam_AnimateStatic] != 0.0 ? frame : 0u);
    a.static_amount = (float)rec.v[kParam_StaticAmount] / 100.f;
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,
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

}  // namespace fx_static_dissolve
