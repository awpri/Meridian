// T1-24 MRD Convolve Comp — effect hooks surface (convolve engine + a premultiplied composite).
#pragma once
#include "aegl/aegl.h"
#include "mrd/convolve.h"

namespace fx_convolve_comp {

const aegl::EffectHooks& Hooks();
// which 0 = the background (this layer), 1 = the foreground.
mrd::ConvolveArgs Decode(const aegl::Recipe& rec, int which);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_convolve_comp
