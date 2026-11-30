// T8-51 MRD Static Dissolve — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/transition_x.h"

namespace fx_static_dissolve {

const aegl::EffectHooks& Hooks();
mrd::StaticDissolveArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_static_dissolve
