// T2-33 MRD Night Sky — effect hooks surface (night-sky engine; catalog NightSky).
#pragma once
#include "aegl/aegl.h"
#include "mrd/nightsky.h"

namespace fx_night_sky {

const aegl::EffectHooks& Hooks();
mrd::SkyArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_night_sky
