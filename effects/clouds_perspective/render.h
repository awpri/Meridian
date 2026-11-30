// T4-46 MRD Perspective Clouds — effect hooks surface (texture engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/texture.h"

namespace fx_clouds_perspective {

const aegl::EffectHooks& Hooks();
mrd::TextureArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_clouds_perspective
