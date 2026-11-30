// T8-47 MRD Through Film Burn — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_film_burn {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_film_burn_gen;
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

bool TimeVarying(const aegl::Recipe&) { return true; }

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_film_burn_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_film_burn_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    // Full-res layer size (the geometry is frame-relative).
    float lwf = (float)rec.ref_width, lhf = (float)rec.ref_height;
    if (lwf < 1.f || lhf < 1.f) {
        lwf = (float)(rec.in_rect.right - rec.in_rect.left) / std::max(rec.dsx, 1e-3f);
        lhf = (float)(rec.in_rect.bottom - rec.in_rect.top) / std::max(rec.dsy, 1e-3f);
    }
    const float aa = 0.7f * 0.5f * (1.f / std::max(rec.dsx, 1e-3f) + 1.f / std::max(rec.dsy, 1e-3f));
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 30;
    a.p[0] = lwf;
    a.p[1] = lhf;
    a.i[0] = (int)rec.v[kParam_Sides];
    a.p[2] = std::max((float)(rec.v[kParam_PeakBleedWidth] / 100.0) * lwf * e, 1.f);
    a.p[3] = (float)(rec.v[kParam_PeakIntensity] / 100.0) * e;
    for (int c = 0; c < 3; ++c) {
        a.p[4 + c] = rec.col[kParam_HotColor][c];
        a.p[7 + c] = rec.col[kParam_OuterColor][c];
    }
    a.p[10] = std::max((float)rec.v[kParam_BleedNoiseSize], 4.f);
    a.p[11] = (float)(rec.time_sec * rec.v[kParam_BleedSpeed]);
    // The sprocket margin slides in with the envelope; holes keep their size.
    const float margin = (float)rec.v[kParam_SprocketMargin];
    a.p[12] = margin * e;
    a.p[13] = std::min((float)rec.v[kParam_HoleWidth], 0.9f * std::max(margin, 1.f));
    a.p[15] = std::max((float)rec.v[kParam_HolePitch], 4.f);
    a.p[14] = std::min((float)rec.v[kParam_HoleHeight], 0.9f * a.p[15]);
    a.p[16] = (float)(rec.v[kParam_RollSpeed] * rec.time_sec);
    a.p[17] = aa;
    a.p[18] = (float)(rec.v[kParam_SpeckDensity] / 100.0);
    a.p[19] = std::min(std::max((float)rec.v[kParam_SpeckSize], 0.2f), 25.f);
    a.p[20] = (float)(rec.v[kParam_Specks] / 100.0) * e;
    a.p[21] = (float)(rec.v[kParam_Grain] / 100.0) * e;
    a.salt = seed + (uint32_t)fkey * 7919u;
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

}  // namespace fx_through_film_burn
