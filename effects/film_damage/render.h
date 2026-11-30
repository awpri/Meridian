// T6-03 MRD Film Damage — effect hooks surface (gather-filter engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gather.h"

namespace fx_film_damage {

const aegl::EffectHooks& Hooks();
mrd::GatherArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_film_damage
