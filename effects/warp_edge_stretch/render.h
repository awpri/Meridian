// T3-26 MRD Edge Stretch — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/warps.h"

namespace fx_warp_edge_stretch {

const aegl::EffectHooks& Hooks();
mrd::EdgeStretchArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_warp_edge_stretch
