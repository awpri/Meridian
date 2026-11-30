// T5-14 MRD Beauty — GPU dispatch (relief engine: H, V, composite).
#include "render.h"

#include "aegl/relief_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_beauty {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdReliefH", "MrdReliefV", "MrdReliefComposite", "MrdBeautyMatte"};
const int kMetalKernelCount = 4;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    // The Matte never reaches the relief engine (see render.cpp); it mixes after.
    aegl::GpuCtx c = ctx;
    c.src2 = nullptr;
    PF_Err err = aegl::RunReliefGpu(c, Decode(rec));
    if (err || !ctx.src2) return err;
    using namespace fx_beauty_gen;
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    mrd::MrdBeautyMatteValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.mPitch = (int)(ctx.src2->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.srcW = ctx.src->width;
    v.srcH = ctx.src->height;
    v.mW = ctx.src2->width;
    v.mH = ctx.src2->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.mOffX = ctx.origin2_x;
    v.mOffY = ctx.origin2_y;
    v.useAlpha = (int)rec.v[kParam_MatteChannel] == 2 ? 1 : 0;
    v.show = rec.v[kParam_ShowSkinMask] != 0.0 ? 1 : 0;
    aegl::GpuDispatch d[1];
    d[0] = {"MrdBeautyMatte", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, ctx.src2, ctx.dst, ctx.dst},
            4, &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_beauty
