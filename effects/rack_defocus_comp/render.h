// T1-19 MRD Rack Defocus Comp — effect hooks surface (gather op 7 per layer + a composite).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gather.h"

namespace fx_rack_defocus_comp {

const aegl::EffectHooks& Hooks();
// The Rack Defocus gather (op 7) for one layer: 0 background, 1 middle, 2 foreground.
mrd::GatherArgs Decode(const aegl::Recipe& rec, int which);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_rack_defocus_comp
