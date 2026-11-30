// T2-31 MRD Light 3D — effect hooks surface (light3d engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/light3d.h"

namespace fx_light_3d {

const aegl::EffectHooks& Hooks();
mrd::Light3DArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_light_3d
