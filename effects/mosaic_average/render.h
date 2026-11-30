// T0-07 MRD Mosaic Average — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/cellavg.h"

namespace fx_mosaic_average {

const aegl::EffectHooks& Hooks();
mrd::CellAvgArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_mosaic_average
