// T0-09 MRD Radial Gradient — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gradient.h"

namespace fx_gradient_radial {

const aegl::EffectHooks& Hooks();

// Field precompute shared by CPU and GPU (defined in render.cpp).
mrd::RadialGradientArgs Decode(const aegl::Recipe& rec, int ox, int oy);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_gradient_radial
