// T8-02 MRD Checker Wipe — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/transition.h"

namespace fx_wipe_checker {

const aegl::EffectHooks& Hooks();
mrd::CheckerWipeArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_wipe_checker
