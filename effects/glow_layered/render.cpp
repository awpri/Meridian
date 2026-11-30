// T2-08 MRD Layered Glow — decode + pad + CPU render (glow-family engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_glow_layered {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    aegl::GlowPad(Decode(rec), pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGlowFxCpu(ctx, Decode(rec));
}

// Scale s gets widths (render px) per slot; the engine picks direct or
// pyramid and fills radii / apron.
[[maybe_unused]] void SetScale(mrd::GlowFxArgs& a, int s, const float wx[4], const float wy[4], float g) {
    mrd::GlowSetScale(a, s, wx, wy, g);
}

// One scale with the same width on every slot (full-res px -> render px).
[[maybe_unused]] void UniformScale(mrd::GlowFxArgs& a, const aegl::Recipe& rec, int s, double width, float g) {
    const float wx[4] = {(float)(width * rec.dsx), (float)(width * rec.dsx), (float)(width * rec.dsx),
                          (float)(width * rec.dsx)};
    const float wy[4] = {(float)(width * rec.dsy), (float)(width * rec.dsy), (float)(width * rec.dsy),
                          (float)(width * rec.dsy)};
    SetScale(a, s, wx, wy, g);
}

}  // namespace

mrd::GlowFxArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_glow_layered_gen;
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
    a.c[0] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.c[9] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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
        nullptr,  // clip_output_to_input
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_glow_layered
