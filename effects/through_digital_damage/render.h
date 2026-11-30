// T8-33 MRD Through Digital Damage — effect hooks surface (generic dissolve-through-X).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gather.h"

namespace fx_through_digital_damage {

const aegl::EffectHooks& Hooks();
mrd::GatherArgs Decode(const aegl::Recipe& rec);
float Mix(const aegl::Recipe& rec);       // progress 0..1
float Envelope(const aegl::Recipe& rec);  // 0 at the ends, 1 at the midpoint

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_through_digital_damage
