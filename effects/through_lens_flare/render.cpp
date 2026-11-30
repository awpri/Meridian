// T8-42 MRD Through Lens Flare — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_lens_flare {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_lens_flare_gen;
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

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_lens_flare_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_lens_flare_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 15;
    a.p[0] = (float)(rec.v[kParam_LightStart] + (rec.v[kParam_LightEnd] - rec.v[kParam_LightStart]) * mix);
    a.p[1] = (float)(rec.v2[kParam_LightStart] + (rec.v2[kParam_LightEnd] - rec.v2[kParam_LightStart]) * mix);
    a.p[2] = (float)rec.v[kParam_FlareCenter];
    a.p[3] = (float)rec.v2[kParam_FlareCenter];
    a.p[4] = (float)(rec.v[kParam_PeakBrightness] / 100.0) * e;
    a.p[5] = std::max((float)(rec.v[kParam_Scale] / 100.0) * 0.1f * std::sqrt(lw * lw + lh * lh), 0.5f);
    a.p[6] = rec.col[kParam_Tint][0];
    a.p[7] = rec.col[kParam_Tint][1];
    a.p[8] = rec.col[kParam_Tint][2];
    a.p[9] = std::max((float)rec.v[kParam_GlowSize], 1e-3f);
    a.p[10] = (float)(rec.v[kParam_GlowIntensity] / 100.0);
    a.p[11] = std::max((float)rec.v[kParam_StreakLength], 1e-3f);
    a.p[12] = 0.06f;
    a.p[13] = (float)(rec.v[kParam_StreakIntensity] / 100.0);
    a.p[14] = (float)(rec.v[kParam_StreakAngle] * 0.017453292519943295);
    a.p[15] = (float)std::floor(rec.v[kParam_RayCount] + 0.5);
    a.p[16] = (float)(rec.v[kParam_RayIntensity] / 100.0);
    a.p[17] = 2.f;
    a.p[18] = 0.f;
    a.p[19] = 3.f;
    a.p[20] = 0.15f;
    a.p[21] = (float)(rec.v[kParam_HaloIntensity] / 100.0);
    a.p[22] = 0.05f;
    a.i[0] = (int)(rec.v[kParam_GhostCount] + 0.5);
    a.p[23] = (float)(rec.v[kParam_GhostIntensity] / 100.0);
    a.p[24] = (float)rec.v[kParam_GhostSize];
    a.p[25] = 1.f;
    a.i[1] = 6;
    a.p[26] = 0.3f;
    a.p[27] = 0.f;
    a.salt = (uint32_t)((int32_t)rec.v[kParam_GhostSeed] * 9973);
    a.p[28] = 0.f;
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_through_lens_flare
