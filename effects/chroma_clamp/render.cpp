// T5-03 MRD Chroma Clamp — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_chroma_clamp {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_chroma_clamp_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpChromaClamp;
    a.p[0] = (float)(rec.v[kParam_ChromaScale] / 100.0);
    a.p[1] = (float)(rec.v[kParam_MaxChroma] / 100.0 * 0.5);  // 0.5 = pure red's Cr
    a.p[2] = (float)(rec.v[kParam_LumaScale] / 100.0);
    a.i[0] = rec.v[kParam_ClampLuma] != 0.0 ? 1 : 0;
    a.p[3] = (float)(rec.v[kParam_MinLuma] / 100.0);
    a.p[4] = (float)(rec.v[kParam_MaxLuma] / 100.0);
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

}  // namespace fx_chroma_clamp
