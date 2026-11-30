// T5-05 MRD Tint — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_color_tint {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_color_tint_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpTint;
    a.p[0] = rec.col[kParam_TintDark][0];
    a.p[1] = rec.col[kParam_TintDark][1];
    a.p[2] = rec.col[kParam_TintDark][2];
    a.p[3] = rec.col[kParam_TintLight][0];
    a.p[4] = rec.col[kParam_TintLight][1];
    a.p[5] = rec.col[kParam_TintLight][2];
    a.p[6] = (float)(rec.v[kParam_Amount] / 100.0);
    a.i[0] = rec.v[kParam_PreserveBrightness] != 0.0 ? 1 : 0;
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

}  // namespace fx_color_tint
