// T6-01 MRD Static Grain — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_grain_static {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_grain_static_gen;
    return rec.v[kParam_Animate] != 0.0;
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_grain_static_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    // Frame key: 240 Hz time buckets are distinct for 24/25/30/48/50/60/120 fps.
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    a.op = mrd::kOpStaticGrain;
    a.p[0] = (float)(rec.v[kParam_ColorAmplitude] / 100.0);
    a.p[1] = (float)(rec.v[kParam_MonoAmplitude] / 100.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973 + (rec.v[kParam_Animate] != 0.0 ? fkey * 7919 : 0));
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
        nullptr,  // clip_output_to_input
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_grain_static
