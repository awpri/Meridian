// T1-23 MRD Diffuse — decode + pad + CPU render (gather engine, op 45).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_diffuse {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = (int)std::ceil(a.p[0]) + 1;
    *pad_y = (int)std::ceil(a.p[1]) + 1;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_diffuse_gen::kParam_RepeatEdgePixels] != 0.0;
}

bool TimeVarying(const aegl::Recipe& rec) {
    return rec.v[fx_diffuse_gen::kParam_Animate] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_diffuse_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 45;
    const double amount = std::max(rec.v[kParam_DiffuseAmount], 0.0) * aegl::GatherScale(rec);
    a.p[0] = (float)(amount * std::max(rec.v[kParam_BlurRelX], 0.0) / 100.0);
    a.p[1] = (float)(amount * std::max(rec.v[kParam_BlurRelY], 0.0) / 100.0);
    a.i[0] = (int)rec.v[kParam_Shape] == 1 ? 1 : 2;
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.salt = seed ^ (rec.v[kParam_Animate] != 0.0 ? (uint32_t)rec.frame * 7919u : 0u);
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_diffuse
