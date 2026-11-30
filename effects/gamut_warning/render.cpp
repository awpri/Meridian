// T4-24 MRD Gamut Warning — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_gamut_warning {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_gamut_warning_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpGamutWarning;
    a.p[0] = (float)(rec.v[kParam_MinLuma] / 100.0);
    a.p[1] = (float)(rec.v[kParam_MaxLuma] / 100.0);
    a.p[2] = (float)(rec.v[kParam_MaxChroma] / 100.0 * 0.5);
    a.p[3] = rec.col[kParam_FlagColor][0];
    a.p[4] = rec.col[kParam_FlagColor][1];
    a.p[5] = rec.col[kParam_FlagColor][2];
    a.p[6] = (float)(rec.v[kParam_StripeSize] * 0.5 * (rec.dsx + rec.dsy));
    a.i[0] = (int)rec.v[kParam_Others];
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

}  // namespace fx_gamut_warning
