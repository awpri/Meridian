// T3-31 MRD Kaleido Diamonds — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/kaleido.h"

namespace fx_kaleido_diamonds {

const aegl::EffectHooks& Hooks();
mrd::KaleidoArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_kaleido_diamonds
