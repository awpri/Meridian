// T0-07 MRD Mosaic — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/mosaic.h"

namespace fx_mosaic {

const aegl::EffectHooks& Hooks();

mrd::MosaicArgs Decode(const aegl::Recipe& rec, int ox, int oy);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_mosaic
