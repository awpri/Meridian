// T2-17 MRD Hotspot Flare — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "aegl/hotspot_effect.h"
#include "mrd/gather.h"

namespace fx_hotspot_flare {

const aegl::EffectHooks& Hooks();
mrd::GatherArgs Decode(const aegl::Recipe& rec);
aegl::HotspotTrack DecodeTrack(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_hotspot_flare
