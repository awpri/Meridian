// T4-17 MRD Solarize — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_solarize {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_solarize_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpSolarize;
    a.p[0] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.p[1] = (float)(rec.v[kParam_Softness] / 100.0);
    a.i[0] = (int)rec.v[kParam_Mode];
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_solarize
