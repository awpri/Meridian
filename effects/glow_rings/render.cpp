// T2-07 MRD Ring Glow — decode + pad + CPU render (glow-family engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_glow_rings {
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
    using namespace fx_glow_rings_gen;
    mrd::GlowFxArgs a;
    aegl::FillGlowPlacement(a, rec);
    a.extract = mrd::kGxHighlights;
    a.e[0] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.e[1] = 0.05f;
    a.e[2] = 4.f;
    // Difference of Gaussians per channel: +outer - inner puts a ring near
    // each radius; alpha follows the green ring.
    const double rad[4] = {rec.v[kParam_RedRadius], rec.v[kParam_GreenRadius], rec.v[kParam_BlueRadius],
                           rec.v[kParam_GreenRadius]};
    const double th = rec.v[kParam_Thickness] * 0.5;
    const double sx = rec.v[kParam_WidthRelX] / 100.0 * rec.dsx, sy = rec.v[kParam_WidthRelY] / 100.0 * rec.dsy;
    float ox[4], oy[4], ix[4], iy[4];
    for (int c = 0; c < 4; ++c) {
        ox[c] = (float)((rad[c] + th) * sx);
        oy[c] = (float)((rad[c] + th) * sy);
        ix[c] = (float)(std::max(rad[c] - th, 0.5) * sx);
        iy[c] = (float)(std::max(rad[c] - th, 0.5) * sy);
    }
    SetScale(a, 0, ox, oy, 1.f);
    SetScale(a, 1, ix, iy, -1.f);
    a.nscales = 2;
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

}  // namespace fx_glow_rings
