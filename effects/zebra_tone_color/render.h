// T6-26 MRD Zebra Tone Color — effect hooks surface (color-op engine).
#pragma once
#include "aegl/aegl.h"
#include "mrd/colorops.h"

namespace fx_zebra_tone_color {

const aegl::EffectHooks& Hooks();
mrd::ColorOpArgs Decode(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_zebra_tone_color
