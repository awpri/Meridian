// T0-13 MRD Dissolve — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"

namespace fx_dissolve {

const aegl::EffectHooks& Hooks();

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_dissolve
