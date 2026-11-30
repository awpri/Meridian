// T8-55 MRD Through Energy Zap — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_energy_zap {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_energy_zap_gen;
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunGatherCpu(sub, a);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_energy_zap_gen;
    return rec.v[kParam_WiggleSpeed] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_energy_zap_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_energy_zap_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 34;
    const float ds = aegl::GatherScale(rec);
    a.i[2] = (int)(rec.v[kParam_Detail] + 0.5);
    a.i[3] = (int)(rec.v[kParam_Branches] + 0.5);
    a.p[18] = std::max((float)rec.v[kParam_Amplitude], 0.f) * ds;
    a.p[19] = std::max((float)rec.v[kParam_DetailSize] * ds, 1.f);
    a.p[20] = (float)(rec.time_sec * rec.v[kParam_WiggleSpeed]);
    a.p[21] = std::max((float)rec.v[kParam_CoreWidth], 0.1f) * ds;
    a.p[22] = std::max((float)rec.v[kParam_GlowWidth], 0.1f) * ds;
    a.p[23] = (float)(rec.v[kParam_CoreIntensity] / 100.0) * e;
    a.p[24] = (float)(rec.v[kParam_GlowIntensity] / 100.0) * e;
    for (int c = 0; c < 3; ++c) a.p[25 + c] = rec.col[kParam_GlowColor][c];
    a.p[28] = std::max((float)rec.v[kParam_VaryEndpoint], 0.f) * ds;
    a.p[31] = std::min(std::max((float)(rec.v[kParam_Jaggedness] / 100.0), 0.1f), 0.9f);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.i[0] = 2;
    a.i[1] = (int)(rec.v[kParam_Bolts] + 0.5);
    a.p[0] = (float)rec.v[kParam_Source];
    a.p[1] = (float)rec.v2[kParam_Source];
    a.p[2] = (float)rec.v[kParam_Target];
    a.p[3] = (float)rec.v2[kParam_Target];
    a.p[29] = std::max(2.f * mix - 1.f, 0.f);
    a.p[30] = std::min(2.f * mix, 1.f);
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

}  // namespace fx_through_energy_zap
