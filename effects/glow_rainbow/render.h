// T2-06 MRD Rainbow Glow — effect hooks surface (glow-family engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/glowfx.h"

namespace fx_glow_rainbow {

const aegl::EffectHooks& Hooks();
mrd::GlowFxArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_glow_rainbow
