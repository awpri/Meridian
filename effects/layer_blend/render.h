// T9-09 MRD Layer — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/blend.h"

namespace fx_layer_blend {

const aegl::EffectHooks& Hooks();
mrd::BlendArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_layer_blend
