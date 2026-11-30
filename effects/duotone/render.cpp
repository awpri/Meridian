// T4-20 MRD Duotone — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_duotone {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_duotone_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpDuotone;
    a.p[0] = rec.col[kParam_Dark][0];
    a.p[1] = rec.col[kParam_Dark][1];
    a.p[2] = rec.col[kParam_Dark][2];
    a.p[3] = rec.col[kParam_Light][0];
    a.p[4] = rec.col[kParam_Light][1];
    a.p[5] = rec.col[kParam_Light][2];
    a.p[6] = (float)(rec.v[kParam_Amount] / 100.0);
    a.p[7] = (float)rec.v[kParam_Balance];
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

}  // namespace fx_duotone
