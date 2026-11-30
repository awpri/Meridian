// T4-14 MRD Halftone Color — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/relief.h"

namespace fx_halftone_color {

const aegl::EffectHooks& Hooks();
mrd::ReliefArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_halftone_color
