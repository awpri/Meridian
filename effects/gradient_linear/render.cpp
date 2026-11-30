// T5-06 MRD Linear Gradient — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_gradient_linear {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_gradient_linear_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpLinearGradient;
    a.p[0] = (float)rec.v[kParam_Start];
    a.p[1] = (float)rec.v2[kParam_Start];
    a.p[2] = (float)rec.v[kParam_End];
    a.p[3] = (float)rec.v2[kParam_End];
    a.p[4] = rec.col[kParam_StartColor][0];
    a.p[5] = rec.col[kParam_StartColor][1];
    a.p[6] = rec.col[kParam_StartColor][2];
    a.p[7] = rec.col[kParam_EndColor][0];
    a.p[8] = rec.col[kParam_EndColor][1];
    a.p[9] = rec.col[kParam_EndColor][2];
    a.p[10] = (float)(rec.v[kParam_AddNoise] / 100.0 * 0.05);
    a.p[11] = (float)(rec.v[kParam_Opacity] / 100.0);
    a.i[0] = (int)rec.v[kParam_Blend];
    a.i[1] = rec.v[kParam_FillLayer] != 0.0 ? 1 : 0;
    a.salt = 0x6AD1u;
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

}  // namespace fx_gradient_linear
