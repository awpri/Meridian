// T8-32 MRD Diffuse Dissolve — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/transition_x.h"

namespace fx_diffuse_dissolve {

const aegl::EffectHooks& Hooks();
mrd::DiffuseDissolveArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_diffuse_dissolve
