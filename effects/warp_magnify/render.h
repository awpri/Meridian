// T3-11 MRD Magnify — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/warps.h"

namespace fx_warp_magnify {

const aegl::EffectHooks& Hooks();
mrd::MagnifyWarpArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_warp_magnify
