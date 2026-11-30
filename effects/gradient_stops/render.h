// MRD Gradient Stops — effect hooks surface (multi-stop gradient engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gradstops_render.h"

namespace fx_gradient_stops {

const aegl::EffectHooks& Hooks();
mrd::GradStopsArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_gradient_stops
