// T0-01 MRD Gauss Blur — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"

namespace fx_blur_gauss {

// Function-local static inside — safe against cross-TU init order.
const aegl::EffectHooks& Hooks();

// Shared param decoding used by pad + CPU + GPU (defined in render.cpp).
struct BlurSetup {
    float width_x, width_y;  // render-space, downsample-scaled; 0 = axis disabled
    int filter;              // mrd::BlurFilter (popup value)
    int edge;                // mrd::EdgeMode  (popup value)
    int radius_x, radius_y;
};
BlurSetup DecodeSetup(const aegl::Recipe& rec);

#if MRD_HAS_METAL
// Defined in gpu.cpp (which embeds the build-time preprocessed kernel source).
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_blur_gauss
