// T5-16 MRD Gradient Multi — decode + pad + CPU render (gather engine, op 43).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_gradient_multi {
namespace {

// A point op: no neighborhood.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    (void)rec;
    *pad_x = 0;
    *pad_y = 0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_gradient_multi_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 43;
    const int n = std::min(std::max((int)std::lround(rec.v[kParam_Points]), 2), 6);
    a.i[1] = n;
    const int kp[6] = {kParam_Point1, kParam_Point2, kParam_Point3, kParam_Point4, kParam_Point5, kParam_Point6};
    const int kc[6] = {kParam_Color1, kParam_Color2, kParam_Color3, kParam_Color4, kParam_Color5, kParam_Color6};
    for (int k = 0; k < 6; ++k) {
        a.p[5 * k] = (float)rec.v[kp[k]];
        a.p[5 * k + 1] = (float)rec.v2[kp[k]];
        for (int c = 0; c < 3; ++c) a.p[5 * k + 2 + c] = rec.col[kc[k]][c];
    }
    // Falloff q in hundredths (the p slots are all taken): weights 1 / (d^2 + 1)^(q/2).
    a.i[2] = (int)std::lround(std::min(std::max(rec.v[kParam_Falloff], 0.5), 8.0) * 100.0);
    a.i[3] = std::min(std::max((int)rec.v[kParam_BlendMode] - 1, 0), 4);
    a.p[30] = (float)(std::min(std::max(rec.v[kParam_Opacity], 0.0), 100.0) / 100.0);
    a.p[31] = (float)(rec.v[kParam_Dither] / 100.0) * (2.f / 255.f);
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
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

}  // namespace fx_gradient_multi
