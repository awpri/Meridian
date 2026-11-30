// T4-22 MRD Quadtone — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_quadtone {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_quadtone_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpQuadtone;
    a.p[0] = rec.col[kParam_Color1][0];
    a.p[1] = rec.col[kParam_Color1][1];
    a.p[2] = rec.col[kParam_Color1][2];
    a.p[3] = rec.col[kParam_Color2][0];
    a.p[4] = rec.col[kParam_Color2][1];
    a.p[5] = rec.col[kParam_Color2][2];
    a.p[6] = rec.col[kParam_Color3][0];
    a.p[7] = rec.col[kParam_Color3][1];
    a.p[8] = rec.col[kParam_Color3][2];
    a.p[9] = rec.col[kParam_Color4][0];
    a.p[10] = rec.col[kParam_Color4][1];
    a.p[11] = rec.col[kParam_Color4][2];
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

}  // namespace fx_quadtone
