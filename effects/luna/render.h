// T2-32 MRD Moon — effect hooks surface (gather engine, op 44).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gather.h"

namespace fx_luna {

const aegl::EffectHooks& Hooks();
mrd::GatherArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_luna
