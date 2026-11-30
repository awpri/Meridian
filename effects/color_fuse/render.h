// T5-04 MRD Look Blend — effect hooks surface (look engine; catalog ColorFuse).
#pragma once
#include "aegl/aegl.h"
#include "mrd/looks.h"

namespace fx_color_fuse {

const aegl::EffectHooks& Hooks();
mrd::LookArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_color_fuse
