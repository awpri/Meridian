// T8-40 MRD Through Glow — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/blur.h"
#include "mrd/glow.h"
#include "mrd/transition.h"

namespace fx_through_glow {

// Per-frame decode: crossfade mix + envelope-scaled glow (intensity ramps;
// width is constant so the pad is progress-independent).
struct ThroughGlowSetup {
    float mix = 0.f;
    mrd::GlowArgs args;
    int radius_x = 0, radius_y = 0;
};

const aegl::EffectHooks& Hooks();
ThroughGlowSetup DecodeSetup(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_through_glow
