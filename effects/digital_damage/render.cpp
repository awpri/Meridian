// T6-10 MRD Digital Damage — decode + pad + CPU render (gather engine, op 13).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_digital_damage {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const float reach = (std::fabs(a.p[1]) + 1.f) * a.p[4] + std::fabs(a.p[9]) + a.p[4];
    *pad_x = (int)std::ceil(reach) + 2;
    *pad_y = (int)std::ceil((std::fabs(a.p[1]) + 1.f) * a.p[4] + a.p[4]) + 2;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_digital_damage_gen::kParam_RepeatEdgePixels] != 0.0;
}

bool TimeVarying(const aegl::Recipe&) { return true; }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_digital_damage_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 13;
    // Per-frame randomness: 240 Hz time buckets are distinct at 24..120 fps.
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    const float sc = aegl::GatherScale(rec);
    float lw = (float)rec.ref_width, lh = (float)rec.ref_height;  // full-res layer
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left) * a.inv_dsx;
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top) * a.inv_dsy;
    }
    (void)lw;
    (void)lh;
    (void)sc;
    (void)fkey;
    // The damage pattern re-rolls Change Rate times per second.
    const double cr = rec.v[kParam_ChangeRate];
    const int32_t dkey = cr > 0.0 ? (int32_t)std::floor(rec.time_sec * cr) : 0;
    a.salt = seed + (uint32_t)dkey * 7919u;
    a.p[4] = std::max((float)rec.v[kParam_BlockSize] * sc, 1.f);
    a.p[0] = (float)(rec.v[kParam_Density] / 100.0);
    a.p[5] = (float)(rec.v[kParam_ShiftWeight] / 100.0);
    a.p[6] = (float)(rec.v[kParam_PixelizeWeight] / 100.0);
    a.p[7] = (float)(rec.v[kParam_ColorWeight] / 100.0);
    a.p[8] = (float)(rec.v[kParam_NoiseWeight] / 100.0);
    a.p[1] = (float)rec.v[kParam_ShiftReach];
    a.p[2] = (float)rec.v[kParam_ColorLevels];
    a.p[3] = (float)(rec.v[kParam_TearProbability] / 100.0);
    a.p[9] = (float)rec.v[kParam_TearReach] * rec.dsx;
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

}  // namespace fx_digital_damage
