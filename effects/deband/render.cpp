// T1-16 MRD Deband — decode + pad + CPU render (gather engine, op 6).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_deband {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = a.i[0] + 2;
    *pad_y = a.i[0] + 2;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_deband_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_deband_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 6;
    a.i[0] = std::max(1, (int)std::floor(rec.v[kParam_DiffuseRadius] * aegl::GatherScale(rec) + 0.5));
    a.i[1] = (int)rec.v[kParam_Show];
    a.p[0] = (float)(rec.v[kParam_DiffuseThreshold] / 255.0);
    a.p[1] = (float)(rec.v[kParam_EdgeThreshold] / 255.0);
    a.p[2] = (float)(rec.v[kParam_Grain] / 255.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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

}  // namespace fx_deband
