// T4-21 MRD Tritone — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_tritone {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_tritone_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpTritone;
    a.p[0] = rec.col[kParam_Shadows][0];
    a.p[1] = rec.col[kParam_Shadows][1];
    a.p[2] = rec.col[kParam_Shadows][2];
    a.p[3] = rec.col[kParam_Midtones][0];
    a.p[4] = rec.col[kParam_Midtones][1];
    a.p[5] = rec.col[kParam_Midtones][2];
    a.p[6] = rec.col[kParam_Highlights][0];
    a.p[7] = rec.col[kParam_Highlights][1];
    a.p[8] = rec.col[kParam_Highlights][2];
    a.p[9] = (float)(rec.v[kParam_Midpoint] / 100.0);
    a.p[10] = (float)(rec.v[kParam_Amount] / 100.0);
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

}  // namespace fx_tritone
