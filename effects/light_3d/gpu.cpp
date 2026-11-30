// T2-31 MRD Light 3D — GPU dispatch (one MrdLight3D pass).
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"
#include "mrd_kernel_values.h"

namespace fx_light_3d {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdLight3D"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::Light3DArgs a = Decode(rec);
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const PF_EffectWorld* nw = ctx.src2 ? ctx.src2 : ctx.src;
    mrd::MrdLight3DValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.nPitch = (int)(nw->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.srcW = ctx.src->width;
    v.srcH = ctx.src->height;
    v.nW = nw->width;
    v.nH = nw->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.nOffX = ctx.src2 ? ctx.origin2_x : 0;
    v.nOffY = ctx.src2 ? ctx.origin2_y : 0;
    v.hasN = ctx.src2 ? 1 : 0;
    v.nlights = a.nlights;
    v.yUp = a.y_up;
    v.showNormals = a.show_normals;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    for (int k = 0; k < mrd::kLight3DMaxLights; ++k)
        for (int c = 0; c < 3; ++c) {
            v.l[k][c] = a.lp[k][c];
            v.c[k][c] = a.lc[k][c];
        }
    for (int c = 0; c < 3; ++c) v.amb[c] = a.amb[c];
    v.kd = a.kd;
    v.ks = a.ks;
    v.shin = a.shin;
    v.falloff = a.falloff;
    aegl::GpuDispatch d[1];
    d[0] = {"MrdLight3D", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, nw, ctx.dst, nullptr}, 3,
            &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_light_3d
