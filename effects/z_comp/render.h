// T5-11 MRD Z Comp — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/zcomp.h"

namespace fx_z_comp {

// Depth Source popup -> aegl::kDepthSrc* (aegl/depth_source.h): Depth Layers = kDepthSrcLayer, then Classic, AI.
int Source(const aegl::Recipe& rec);
const aegl::EffectHooks& Hooks();
const aegl::TimeHooks& Time();
mrd::ZCompArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_z_comp
