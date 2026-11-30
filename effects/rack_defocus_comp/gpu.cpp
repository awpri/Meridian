// T1-19 MRD Rack Defocus Comp — GPU dispatch: MrdGather (op 7) per connected layer into
// scratch worlds, then MrdRackComp (foreground over middle over background).
#include "render.h"

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "mrd_kernel_values.h"

namespace fx_rack_defocus_comp {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGather", "MrdRackComp"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int dw = ctx.dst->width, dh = ctx.dst->height;
    PF_EffectWorld* in[3] = {ctx.src, ctx.aux[0], ctx.src2};
    const int ox[3] = {ctx.origin_x, ctx.aux_origin_x[0], ctx.origin2_x};
    const int oy[3] = {ctx.origin_y, ctx.aux_origin_y[0], ctx.origin2_y};
    PF_EffectWorld* sc[3] = {nullptr, nullptr, nullptr};
    PF_Err err = PF_Err_NONE;
    for (int k = 0; k < 3 && !err; ++k) {
        if (!in[k]) continue;
        err = aegl::GpuCreateWorld(ctx, dw, dh, &sc[k]);
        if (err) break;
        aegl::GpuCtx sub = ctx;
        sub.src = in[k];
        sub.origin_x = ox[k];
        sub.origin_y = oy[k];
        sub.dst = sc[k];
        sub.src2 = nullptr;
        err = aegl::RunGatherGpu(sub, Decode(rec, k));
    }
    if (!err) {
        mrd::MrdRackCompValues v;
        PF_EffectWorld* any = sc[0] ? sc[0] : ctx.dst;  // placeholder for missing layers
        v.pitch = (int)(any->rowbytes / kBpp);
        v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
        v.in16f = 0;
        v.dstW = dw;
        v.dstH = dh;
        v.hasB = sc[0] ? 1 : 0;
        v.hasM = sc[1] ? 1 : 0;
        v.hasF = sc[2] ? 1 : 0;
        v.mPitch = sc[1] ? (int)(sc[1]->rowbytes / kBpp) : v.pitch;
        v.fPitch = sc[2] ? (int)(sc[2]->rowbytes / kBpp) : v.pitch;
        aegl::GpuDispatch d[1];
        d[0] = {"MrdRackComp", (unsigned)dw, (unsigned)dh,
                {sc[0] ? sc[0] : any, sc[1] ? sc[1] : any, sc[2] ? sc[2] : any, ctx.dst}, 4, &v, sizeof(v)};
        err = aegl::GpuRun(ctx, d, 1);
    }
    PF_Err e2 = PF_Err_NONE;
    for (PF_EffectWorld* w : sc) {
        if (!w) continue;
        const PF_Err de = aegl::GpuDisposeWorld(ctx, w);
        if (!e2) e2 = de;
    }
    return err ? err : e2;
}

}  // namespace fx_rack_defocus_comp
