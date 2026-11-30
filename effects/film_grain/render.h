// T0-04 MRD Film Grain — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/grain.h"

namespace fx_film_grain {

const aegl::EffectHooks& Hooks();

// Shared param decode used by CPU and GPU (defined in render.cpp).
mrd::GrainArgs Decode(const aegl::Recipe& rec, int ox, int oy);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_film_grain
