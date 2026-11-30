// T6-24 MRD Infill — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/infill.h"

namespace fx_infill {

const aegl::EffectHooks& Hooks();
mrd::InfillArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_infill
