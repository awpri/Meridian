// T1-02 MRD Channel Blur — effect hooks surface (per-channel separable blur engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/chanblur.h"

namespace fx_blur_channels {

const aegl::EffectHooks& Hooks();
mrd::ChanBlurArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_blur_channels
