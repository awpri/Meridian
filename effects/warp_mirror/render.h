// T3-28 MRD Warped Mirror — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/warps.h"

namespace fx_warp_mirror {

const aegl::EffectHooks& Hooks();
mrd::MirrorWarpArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_warp_mirror
