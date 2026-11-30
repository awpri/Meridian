// T7-04 MRD Time Displacement — effect hooks surface (time engine; TimeOp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/timeops.h"

namespace fx_time_displacement {

const aegl::EffectHooks& Hooks();
const aegl::TimeHooks& Time();
mrd::TimeArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_time_displacement
