// T2-09 MRD Z Glow — effect hooks surface (glow-family engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/glowfx.h"

namespace fx_z_glow {

// Depth Source popup: aegl::kDepthSrc* (aegl/depth_source.h).
int Source(const aegl::Recipe& rec);
const aegl::EffectHooks& Hooks();
const aegl::TimeHooks& Time();
mrd::GlowFxArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_z_glow
