// T2-18 MRD Flare Designer — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/freelens.h"

namespace fx_free_lens {

const aegl::EffectHooks& Hooks();
mrd::FreeLensArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_free_lens
