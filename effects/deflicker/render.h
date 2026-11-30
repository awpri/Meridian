// T6-21 MRD Deflicker — effect hooks surface (time engine, deflicker path).
#pragma once
#include "aegl/aegl.h"
#include "mrd/timeops.h"

namespace fx_deflicker {

const aegl::EffectHooks& Hooks();
const aegl::TimeHooks& Time();
mrd::TimeGainArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_deflicker
