// T8-01 MRD Clock Wipe — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/transition.h"

namespace fx_wipe_clock {

const aegl::EffectHooks& Hooks();
mrd::ClockWipeArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_wipe_clock
