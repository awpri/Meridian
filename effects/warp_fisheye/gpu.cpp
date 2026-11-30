// T3-10 MRD Fisheye — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_fisheye {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdFisheyeWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::FisheyeWarpArgs a = Decode(rec);
    mrd::MrdFisheyeWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.invRadius = a.inv_radius;
    v.expo = a.expo;
    return aegl::RunWarpGpu(ctx, "MrdFisheyeWarp", &v, sizeof(v));
}

}  // namespace fx_warp_fisheye
