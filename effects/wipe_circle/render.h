// T0-12 MRD Circle Wipe — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/transition.h"

namespace fx_wipe_circle {

const aegl::EffectHooks& Hooks();

// Field precompute shared by CPU and GPU (defined in render.cpp; origins filled
// by each path).
mrd::CircleWipeArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_wipe_circle
