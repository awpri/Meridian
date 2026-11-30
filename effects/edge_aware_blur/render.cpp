// T1-05 MRD Edge-Aware Blur — decode + pad + CPU render (gather engine, op 5).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_edge_aware_blur {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = a.i[0] + 1;
    *pad_y = a.i[0] + 1;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_edge_aware_blur_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_edge_aware_blur_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 5;
    const int r = (int)std::floor(rec.v[kParam_Radius] * aegl::GatherScale(rec) + 0.5);
    const int R = std::min(std::max(r, 0), 20);
    a.i[0] = R;
    const double ss = std::max(0.5 * R, 0.5);
    a.p[0] = (float)(1.0 / (2.0 * ss * ss));
    const double sr = std::max(rec.v[kParam_Tolerance] / 100.0, 1e-3);
    a.p[1] = (float)(1.0 / (2.0 * sr * sr));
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
        Clip,  // Repeat Edge Pixels keeps the result on the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_edge_aware_blur
