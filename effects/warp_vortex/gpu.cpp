// T3-18 MRD Vortex — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_vortex {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdVortexWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::VortexWarpArgs a = Decode(rec);
    mrd::MrdVortexWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.invRadius = a.inv_radius;
    v.twist = a.twist;
    v.offset = a.offset;
    return aegl::RunWarpGpu(ctx, "MrdVortexWarp", &v, sizeof(v));
}

}  // namespace fx_warp_vortex
