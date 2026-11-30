// T0-02 MRD Sharpen — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"

namespace fx_sharpen {

const aegl::EffectHooks& Hooks();

// Shared param decoding used by pad + CPU + GPU (defined in render.cpp).
struct SharpenSetup {
    float amount;            // unsharp gain k (percent / 100)
    float width_x, width_y;  // internal blur widths, downsample-scaled
    int radius_x, radius_y;
};
SharpenSetup DecodeSetup(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_sharpen
