// T8-74 MRD Channel Surf — effect hooks surface (dissolve-through-X on the TV damage op).
#pragma once
#include "aegl/aegl.h"
#include "mrd/gather.h"

namespace fx_tv_channel_change {

const aegl::EffectHooks& Hooks();
mrd::GatherArgs Decode(const aegl::Recipe& rec);
float Mix(const aegl::Recipe& rec);       // a cut: 0 before the halfway point, 1 from it
float Envelope(const aegl::Recipe& rec);  // bad reception: 0 at the ends, 1 at the cut

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_tv_channel_change
