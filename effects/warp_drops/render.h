// T3-09 MRD Water Drops — effect hooks surface.
#pragma once
#include "aegl/aegl.h"
#include "mrd/hotspot.h"
#include "mrd/warps.h"

namespace fx_warp_drops {

const aegl::EffectHooks& Hooks();
mrd::DropsWarpArgs Decode(const aegl::Recipe& rec);

// Centers From: Centers Layer — the spot search over the Centers layer.
struct DropCenters {
    bool from_layer = false;
    mrd::HotspotArgs h;
    int sep = 2;
    float thr = 0.5f, den = 0.5f;  // spot luma threshold; 1 - thr (floored)
};
DropCenters DecodeCenters(const aegl::Recipe& rec);

#if MRD_HAS_METAL
const char* MetalSource();
extern const char* const kMetalKernelNames[];
extern const int kMetalKernelCount;
PF_Err RenderGpu(const aegl::GpuCtx&, const aegl::Recipe&);
#endif

}  // namespace fx_warp_drops
