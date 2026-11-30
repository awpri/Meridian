// T8-79 MRD Zoom Push — effect hooks surface (through-X on the zoom-burst gather op).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gather.h"

namespace fx_hyper_push {

const aegl::EffectHooks& Hooks();
float Mix(const aegl::Recipe& rec);
float Envelope(const aegl::Recipe& rec);
// side 0 = the outgoing layer, 1 = the incoming one.
mrd::GatherArgs Decode(const aegl::Recipe& rec, int side);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_hyper_push
