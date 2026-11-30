// T8-30 MRD Through Blur — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/blur.h"
#include "mrd/transition.h"

namespace fx_through_blur {

// Per-frame decode: crossfade mix + envelope-scaled blur widths (render space).
struct ThroughBlurSetup {
    float mix = 0.f;
    float width_x = 0.f, width_y = 0.f;
    int radius_x = 0, radius_y = 0;
};

const aegl::EffectHooks& Hooks();
ThroughBlurSetup DecodeSetup(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_through_blur
