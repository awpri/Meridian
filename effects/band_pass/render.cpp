// T9-05 MRD Band Pass — decode + pad + CPU render (glow-family engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_band_pass {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    aegl::GlowPad(Decode(rec), pad_x, pad_y);
}

bool Clip(const aegl::Recipe&) { return true; }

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
    using namespace fx_band_pass_gen;
    mrd::GlowFxArgs a;
    aegl::FillGlowPlacement(a, rec);
    // The whole premultiplied source (mask extract, threshold below any luma).
    a.extract = mrd::kGxMask;
    a.e[0] = -1.f;
    a.e[1] = 0.f;
    a.e[6] = 1.f;
    UniformScale(a, rec, 0, std::max(rec.v[kParam_LowCutoff], 0.5), 1.f);
    UniformScale(a, rec, 1, std::max(rec.v[kParam_HighCutoff], 1.0), -1.f);
    a.nscales = 2;
    a.composite = mrd::kGcBandPass;
    a.c[0] = (float)(rec.v[kParam_Contrast] / 100.0);
    a.c[1] = (float)(rec.v[kParam_Gray] / 100.0);
    a.c[2] = rec.v[kParam_Mono] != 0.0 ? 1.f : 0.f;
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
        Clip,  // the band never grows the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_band_pass
