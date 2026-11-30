// T8-71 MRD Parallax Strips Transition — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/motion.h"

namespace fx_parallax_strips_transition {

const aegl::EffectHooks& Hooks();
mrd::MotionArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_parallax_strips_transition
