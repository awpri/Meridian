// T6-20 MRD Flicker Match Color — effect hooks surface (time engine, deflicker path).
#pragma once
#include "aegl/aegl.h"
#include "mrd/timeops.h"

namespace fx_flicker_match_color {

const aegl::EffectHooks& Hooks();

mrd::TimeGainArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_flicker_match_color
