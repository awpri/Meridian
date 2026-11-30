// T8-44 MRD Luma Dissolve — CPU render.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_luma_dissolve {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::LumaDissolveRender<mrd::Px8>,
                            mrd::LumaDissolveRender<mrd::Px16>,
                            mrd::LumaDissolveRender<mrd::PxF>);
}

}  // namespace

mrd::LumaDissolveArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_luma_dissolve_gen;
    mrd::LumaDissolveArgs a;
    // Order "Bright First" = the engine's invert (field -> 1 - luma).
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         (int)rec.v[kParam_Order] == 2);
    a.source = (int)rec.v[kParam_LumaSource];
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_luma_dissolve
