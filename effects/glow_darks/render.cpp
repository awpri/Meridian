// T2-02 MRD Dark Glow — decode + pad + CPU render (glow-family engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_glow_darks {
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
    using namespace fx_glow_darks_gen;
    mrd::GlowFxArgs a;
    aegl::FillGlowPlacement(a, rec);
    a.extract = mrd::kGxDarks;
    a.e[0] = (float)(rec.v[kParam_Threshold] / 100.0);
    UniformScale(a, rec, 0, rec.v[kParam_Width], 1.f);
    a.composite = mrd::kGcDarken;
    a.c[0] = (float)(rec.v[kParam_Darkness] / 100.0);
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

}  // namespace fx_glow_darks
