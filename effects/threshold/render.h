// T0-08 MRD Threshold — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"

namespace fx_threshold {

const aegl::EffectHooks& Hooks();

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_threshold
