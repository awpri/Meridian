// T2-14 MRD Contour Rays — GPU dispatch (shared gather kernel).
#include "render.h"

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_edge_rays {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGather", "MrdEdgeRaysMatte"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    if (!ctx.src2) return aegl::RunGatherGpu(ctx, Decode(rec));
    const mrd::GatherArgs a = Decode(rec);
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    mrd::MrdRaysMatteValues v;
    aegl::FillGatherValues(ctx, a, v.g);
    v.mPitch = (int)(ctx.src2->rowbytes / kBpp);
    v.mW = ctx.src2->width;
    v.mH = ctx.src2->height;
    v.mtype = MatteType(rec);
    v.mx0 = a.layer_x0 - (float)ctx.origin2_x;
    v.my0 = a.layer_y0 - (float)ctx.origin2_y;
    aegl::GpuDispatch d[1];
    d[0] = {"MrdEdgeRaysMatte", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.src2, ctx.dst, nullptr}, 3, &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_edge_rays
