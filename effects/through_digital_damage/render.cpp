// T8-33 MRD Through Digital Damage — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_digital_damage {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_digital_damage_gen;
    const mrd::GatherArgs a = Decode(rec);
    const float reach = (std::fabs(a.p[1]) + 1.f) * a.p[4] + std::fabs(a.p[9]) + a.p[4];
    *pad_x = (int)std::ceil(reach) + 2;
    *pad_y = (int)std::ceil((std::fabs(a.p[1]) + 1.f) * a.p[4] + a.p[4]) + 2;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunGatherCpu(sub, a);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_digital_damage_gen;
    return rec.v[kParam_ChangeRate] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_digital_damage_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_digital_damage_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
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
    a.p[0] = (float)(rec.v[kParam_Density] / 100.0) * e;
    a.p[5] = (float)(rec.v[kParam_ShiftWeight] / 100.0);
    a.p[6] = (float)(rec.v[kParam_PixelizeWeight] / 100.0);
    a.p[7] = (float)(rec.v[kParam_ColorWeight] / 100.0);
    a.p[8] = (float)(rec.v[kParam_NoiseWeight] / 100.0);
    a.p[1] = (float)rec.v[kParam_ShiftReach];
    a.p[2] = (float)rec.v[kParam_ColorLevels];
    a.p[3] = (float)(rec.v[kParam_TearProbability] / 100.0) * e;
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
        nullptr,  // clipping would drop the B side
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_through_digital_damage
