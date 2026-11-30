// T8-67 MRD Lightning From Edges — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/zapfan.h"

namespace fx_zap_from {

const aegl::EffectHooks& Hooks();
mrd::ZapFanArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_zap_from
