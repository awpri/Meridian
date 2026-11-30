// T2-05 MRD Noise Glow — decode + pad + CPU render (glow-family engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_glow_noise {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    aegl::GlowPad(Decode(rec), pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGlowFxCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_glow_noise_gen;
    return rec.v[kParam_SpreadSpeed] != 0.0 || rec.v[kParam_JitterRate] != 0.0;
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
    using namespace fx_glow_noise_gen;
    mrd::GlowFxArgs a;
    aegl::FillGlowPlacement(a, rec);
    a.extract = mrd::kGxHighlights;
    a.e[0] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.e[1] = 0.05f;
    a.c[6] = (float)std::max(1.0, rec.v[kParam_NoiseSize]);
    a.c[11] = (float)(rec.v[kParam_SpreadSpeed] * rec.time_sec);
    a.c[8] = std::max((float)(rec.v[kParam_NoiseContrast] / 100.0), 1e-3f);
    const double jr = rec.v[kParam_JitterRate];
    const int32_t jit = jr > 0.0 ? (int32_t)std::floor(rec.time_sec * jr) : 0;
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973 + jit * 7919);
    UniformScale(a, rec, 0, rec.v[kParam_Width], 1.f);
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_glow_noise
