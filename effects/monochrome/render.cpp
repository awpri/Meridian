// T4-23 MRD Monochrome — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_monochrome {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_monochrome_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpMonochrome;
    double w[3] = {rec.v[kParam_RedWeight], rec.v[kParam_GreenWeight], rec.v[kParam_BlueWeight]};
    const double sum = w[0] + w[1] + w[2];
    for (int k = 0; k < 3; ++k) a.p[k] = (float)(std::fabs(sum) > 1e-6 ? w[k] / sum : 1.0 / 3.0);
    a.p[3] = rec.col[kParam_Tint][0];
    a.p[4] = rec.col[kParam_Tint][1];
    a.p[5] = rec.col[kParam_Tint][2];
    a.p[6] = (float)(rec.v[kParam_Amount] / 100.0);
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

}  // namespace fx_monochrome
