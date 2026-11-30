// T4-31 MRD Folded Texture — effect hooks surface (texture engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/texture.h"

namespace fx_texture_folded {

const aegl::EffectHooks& Hooks();
mrd::TextureArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_texture_folded
