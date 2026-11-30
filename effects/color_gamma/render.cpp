// T5-01 MRD Gamma — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_color_gamma {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_color_gamma_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpGamma;
    const bool remove = (int)rec.v[kParam_Direction] == 2;
    const double m = rec.v[kParam_Gamma];
    const double g[3] = {m * rec.v[kParam_RedGamma], m * rec.v[kParam_GreenGamma],
                         m * rec.v[kParam_BlueGamma]};
    for (int c = 0; c < 3; ++c) {
        const double gc = g[c] < 1e-4 ? 1e-4 : g[c];
        a.p[c] = (float)(remove ? gc : 1.0 / gc);
    }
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

}  // namespace fx_color_gamma
