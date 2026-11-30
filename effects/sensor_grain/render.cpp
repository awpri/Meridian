// T6-02 MRD Sensor Grain — decode + pad + CPU render (gather engine, op 36).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_sensor_grain {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_sensor_grain_gen;
    return rec.v[kParam_Animate] != 0.0 && rec.v[kParam_Amount] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_sensor_grain_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 36;
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    a.p[0] = (float)(rec.v[kParam_Amount] / 100.0) * 0.5f;
    a.p[1] = std::max((float)rec.v[kParam_Size], 0.5f);
    a.p[2] = std::max((float)(rec.v[kParam_RedSize] / 100.0), 0.1f);
    a.p[3] = std::max((float)(rec.v[kParam_GreenSize] / 100.0), 0.1f);
    a.p[4] = std::max((float)(rec.v[kParam_BlueSize] / 100.0), 0.1f);
    a.p[5] = (float)(rec.v[kParam_RedAmount] / 100.0);
    a.p[6] = (float)(rec.v[kParam_GreenAmount] / 100.0);
    a.p[7] = (float)(rec.v[kParam_BlueAmount] / 100.0);
    a.p[8] = (float)(rec.v[kParam_Chroma] / 100.0);
    a.p[9] = (float)(rec.v[kParam_Shadows] / 100.0);
    a.p[10] = (float)(rec.v[kParam_Midtones] / 100.0);
    a.p[11] = (float)(rec.v[kParam_Highlights] / 100.0);
    a.p[12] = (float)(rec.v[kParam_Clumping] / 100.0);
    a.p[13] = (float)(rec.v[kParam_ShotNoise] / 100.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973) + (rec.v[kParam_Animate] != 0.0 ? (uint32_t)fkey * 7919u : 0u);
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
        nullptr,  // light spreads past the layer
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_sensor_grain
