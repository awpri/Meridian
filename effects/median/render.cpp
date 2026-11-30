// T1-13 MRD Median — decode + pad + CPU render (gather engine, op 3).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_median {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = a.i[0] + 1;
    *pad_y = a.i[0] + 1;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_median_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_median_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 3;
    const int r = (int)std::floor(rec.v[kParam_Radius] * aegl::GatherScale(rec) + 0.5);
    a.i[0] = std::min(std::max(r, 0), mrd::kGatherMaxMedianRadius);
    a.i[1] = (int)rec.v[kParam_Shape] == 2 ? 1 : 0;
    a.i[2] = rec.v[kParam_MedianAlpha] != 0.0 ? 1 : 0;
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

}  // namespace fx_median
