// T0-10 MRD Drop Shadow — effect hooks surface (consumed by generated registration.cpp).
#pragma once
#include "aegl/aegl.h"
#include "mrd/dropshadow.h"

namespace fx_drop_shadow {

const aegl::EffectHooks& Hooks();

struct ShadowSetup {
    mrd::DropShadowArgs args;  // origins filled at render time
    int radius_x, radius_y;    // blur apron (offset handled separately in pad)
};
ShadowSetup DecodeSetup(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_drop_shadow
