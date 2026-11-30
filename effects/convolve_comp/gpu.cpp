// T1-24 MRD Convolve Comp — GPU dispatch: MrdConvolvePrep + MrdConvolve per connected
// layer into scratch worlds, then MrdRackComp (foreground over background).
#include "render.h"

#include "aegl/convolve_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "mrd_kernel_values.h"

namespace fx_convolve_comp {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdConvolvePrep", "MrdConvolve", "MrdRackComp"};
const int kMetalKernelCount = 3;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int dw = ctx.dst->width, dh = ctx.dst->height;
    PF_EffectWorld* in[2] = {ctx.src, ctx.src2};  // background, foreground
    const int ox[2] = {ctx.origin_x, ctx.origin2_x};
    const int oy[2] = {ctx.origin_y, ctx.origin2_y};
    PF_EffectWorld* sc[2] = {nullptr, nullptr};
    PF_Err err = PF_Err_NONE;
    for (int k = 0; k < 2 && !err; ++k) {
        if (!in[k]) continue;
        err = aegl::GpuCreateWorld(ctx, dw, dh, &sc[k]);
        if (err) break;
        aegl::GpuCtx sub = ctx;
        sub.src = in[k];
        sub.origin_x = ox[k];
        sub.origin_y = oy[k];
        sub.src2 = ctx.aux[0];  // the kernel layer (null: a disc)
        sub.dst = sc[k];
        err = aegl::RunConvolveGpu(sub, Decode(rec, k));
    }
    if (!err) {
        mrd::MrdRackCompValues v;
        PF_EffectWorld* any = sc[0] ? sc[0] : (sc[1] ? sc[1] : ctx.dst);  // placeholder for a missing layer
        v.pitch = (int)(any->rowbytes / kBpp);
        v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
        v.in16f = 0;
        v.dstW = dw;
        v.dstH = dh;
        v.hasB = sc[0] ? 1 : 0;
        v.hasM = 0;
        v.hasF = sc[1] ? 1 : 0;
        v.mPitch = v.pitch;
        v.fPitch = sc[1] ? (int)(sc[1]->rowbytes / kBpp) : v.pitch;
        aegl::GpuDispatch d[1];
        d[0] = {"MrdRackComp", (unsigned)dw, (unsigned)dh,
                {sc[0] ? sc[0] : any, any, sc[1] ? sc[1] : any, ctx.dst}, 4, &v, sizeof(v)};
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

}  // namespace fx_convolve_comp
