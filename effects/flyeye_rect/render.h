// T3-35 MRD Fly's Eye Rect — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/kaleido.h"

namespace fx_flyeye_rect {

const aegl::EffectHooks& Hooks();
mrd::FlyEyeArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_flyeye_rect
