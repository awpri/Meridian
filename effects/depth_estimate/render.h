// MRD Depth Estimate — effect hooks surface (depth estimation engine; TimeOp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/depth.h"

namespace fx_depth_estimate {

const aegl::EffectHooks& Hooks();
const aegl::TimeHooks& Time();
mrd::DepthArgs Decode(const aegl::Recipe& rec);
int Source(const aegl::Recipe& rec);  // aegl::kDepthSrcClassic / kDepthSrcAI (the Method popup)

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_depth_estimate
