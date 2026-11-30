// T3-11 MRD Magnify — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_magnify {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdMagnifyWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::MagnifyWarpArgs a = Decode(rec);
    mrd::MrdMagnifyWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.invRx = a.inv_rx;
    v.invRy = a.inv_ry;
    v.invMag = a.inv_mag;
    v.soft = a.soft;
    return aegl::RunWarpGpu(ctx, "MrdMagnifyWarp", &v, sizeof(v));
}

}  // namespace fx_warp_magnify
