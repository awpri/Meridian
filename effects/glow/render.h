// T0-03 MRD Glow — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/glow.h"

namespace fx_glow {

const aegl::EffectHooks& Hooks();

struct GlowSetup {
    mrd::GlowArgs args;      // origins filled at render time
    int radius_x, radius_y;  // apron for pre-render
};
GlowSetup DecodeSetup(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_glow
