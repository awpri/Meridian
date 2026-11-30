// T0-06 MRD Color Tune — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/color.h"

namespace fx_color_tune {

const aegl::EffectHooks& Hooks();

// Shared param decode used by CPU and GPU (defined in render.cpp).
mrd::ColorTuneArgs Decode(const aegl::Recipe& rec, int ox, int oy);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_color_tune
