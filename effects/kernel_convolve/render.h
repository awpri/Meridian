// T1-15 MRD Kernel Convolve — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/convolve.h"

namespace fx_kernel_convolve {

const aegl::EffectHooks& Hooks();
mrd::ConvolveArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_kernel_convolve
