// T5-13 MRD Color Matrix — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_color_matrix {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_color_matrix_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpMatrix;
    a.p[0] = (float)(rec.v[kParam_RedFromRed] / 100.0);
    a.p[1] = (float)(rec.v[kParam_RedFromGreen] / 100.0);
    a.p[2] = (float)(rec.v[kParam_RedFromBlue] / 100.0);
    a.p[3] = (float)(rec.v[kParam_RedOffset] / 100.0);
    a.p[4] = (float)(rec.v[kParam_GreenFromRed] / 100.0);
    a.p[5] = (float)(rec.v[kParam_GreenFromGreen] / 100.0);
    a.p[6] = (float)(rec.v[kParam_GreenFromBlue] / 100.0);
    a.p[7] = (float)(rec.v[kParam_GreenOffset] / 100.0);
    a.p[8] = (float)(rec.v[kParam_BlueFromRed] / 100.0);
    a.p[9] = (float)(rec.v[kParam_BlueFromGreen] / 100.0);
    a.p[10] = (float)(rec.v[kParam_BlueFromBlue] / 100.0);
    a.p[11] = (float)(rec.v[kParam_BlueOffset] / 100.0);
    a.p[12] = (float)(rec.v[kParam_Amount] / 100.0);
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

}  // namespace fx_color_matrix
