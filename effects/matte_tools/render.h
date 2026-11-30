// T5-09 MRD Matte Tools — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/relief.h"

namespace fx_matte_tools {

const aegl::EffectHooks& Hooks();
mrd::ReliefArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_matte_tools
