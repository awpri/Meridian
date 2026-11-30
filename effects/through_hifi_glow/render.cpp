// T8-41 MRD Through Hi-Fi Glow — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/glowfx_effect.h"
#include "mrd/blur.h"

namespace fx_through_hifi_glow {
namespace {

void UniformScale(mrd::GlowFxArgs& a, const aegl::Recipe& rec, int s, double width, float g) {
    const float wx[4] = {(float)(width * rec.dsx), (float)(width * rec.dsx), (float)(width * rec.dsx),
                         (float)(width * rec.dsx)};
    const float wy[4] = {(float)(width * rec.dsy), (float)(width * rec.dsy), (float)(width * rec.dsy),
                         (float)(width * rec.dsy)};
    mrd::GlowSetScale(a, s, wx, wy, g);
}

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_hifi_glow_gen;
    const mrd::GlowFxArgs a = Decode(rec);
    aegl::GlowPad(a, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GlowFxArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunGlowFxCpu(sub, a);
                               });
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_hifi_glow_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GlowFxArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_hifi_glow_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GlowFxArgs a;
    aegl::FillGlowPlacement(a, rec);
    a.extract = mrd::kGxHighlights;
    a.e[0] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.e[1] = (float)(rec.v[kParam_Knee] / 100.0);
    a.e[3] = rec.col[kParam_Tint][0];
    a.e[4] = rec.col[kParam_Tint][1];
    a.e[5] = rec.col[kParam_Tint][2];
    const int n = std::min(std::max((int)(rec.v[kParam_Layers] + 0.5), 1), 4);
    const double spread = rec.v[kParam_LayerSpread] / 100.0, fall = rec.v[kParam_Falloff] / 100.0;
    double wsum = 0.0, wt = 1.0;
    for (int s = 0; s < n; ++s, wt *= fall) wsum += wt;
    double width = rec.v[kParam_Width];
    wt = 1.0;
    for (int s = 0; s < n; ++s, wt *= fall, width *= spread)
        UniformScale(a, rec, s, width, (float)(wt / (wsum > 0.0 ? wsum : 1.0)));
    a.nscales = n;
    a.composite = (int)rec.v[kParam_Blend] == 2 ? mrd::kGcScreen : mrd::kGcAdd;
    a.c[0] = (float)(rec.v[kParam_PeakIntensity] / 100.0) * e;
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

}  // namespace fx_through_hifi_glow
