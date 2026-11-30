// T6-11 MRD JPEG Damage — decode + pad + CPU render (gather engine, op 14).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_jpeg_damage {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = (int)std::ceil(8.f * a.p[0]) + 2;
    *pad_y = (int)std::ceil(8.f * a.p[0]) + 2;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_jpeg_damage_gen::kParam_RepeatEdgePixels] != 0.0;
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_jpeg_damage_gen;
    return rec.v[kParam_ErrorRate] > 0.0 && rec.v[kParam_ChangeRate] > 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_jpeg_damage_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 14;
    a.p[0] = std::max((float)rec.v[kParam_BlockScale] * aegl::GatherScale(rec), 0.25f);
    const double q = std::min(std::max(rec.v[kParam_Quality], 1.0), 100.0);
    a.p[1] = (float)(q < 50.0 ? 5000.0 / q : 200.0 - 2.0 * q);
    a.p[2] = (float)(rec.v[kParam_LowFrequency] / 100.0);
    a.p[3] = (float)(rec.v[kParam_MidFrequency] / 100.0);
    a.p[4] = (float)(rec.v[kParam_HighFrequency] / 100.0);
    a.p[5] = (float)(rec.v[kParam_ErrorRate] / 100.0);
    a.p[6] = (float)(rec.v[kParam_ErrorAmount] / 100.0 * 4.0);
    const double cr = rec.v[kParam_ChangeRate];
    const int32_t dkey = cr > 0.0 ? (int32_t)std::floor(rec.time_sec * cr) : 0;
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973) + (uint32_t)dkey * 7919u;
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

}  // namespace fx_jpeg_damage
