// T3-17 MRD Transform Warp — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_transform {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTransformWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::TransformWarpArgs a = Decode(rec);
    mrd::MrdTransformWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.ax = a.ax;
    v.ay = a.ay;
    v.px = a.px;
    v.py = a.py;
    v.m00 = a.m00;
    v.m01 = a.m01;
    v.m10 = a.m10;
    v.m11 = a.m11;
    return aegl::RunWarpGpu(ctx, "MrdTransformWarp", &v, sizeof(v));
}

}  // namespace fx_warp_transform
