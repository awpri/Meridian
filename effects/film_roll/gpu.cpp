// T8-75 MRD Film Roll — GPU dispatch: MrdFilmRollComp composes the roll into a scratch
// world (dst plus the damage's margin), then MrdGather (op 10) damages it into dst; the
// exact 0% / 100% frames are MrdThroughMix copies.
#include "render.h"

#include "aegl/gather_effect.h"
#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "mrd_kernel_values.h"

namespace fx_film_roll {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdFilmRollComp", "MrdGather", "MrdThroughMix"};
const int kMetalKernelCount = 3;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const Roll r = DecodeRoll(rec);
    if (!r.on)
        return aegl::RunThroughGpu(ctx, r.mix, false, [](const aegl::GpuCtx&) -> PF_Err { return PF_Err_NONE; });
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int m = r.margin, sw = ctx.dst->width + 2 * m, sh = ctx.dst->height + 2 * m;
    PF_EffectWorld* s = nullptr;
    PF_Err err = aegl::GpuCreateWorld(ctx, sw, sh, &s);
    if (err) return err;
    const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;
    mrd::MrdFilmRollValues v;
    v.aPitch = (int)(ctx.src->rowbytes / kBpp);
    v.bPitch = (int)(b->rowbytes / kBpp);
    v.sPitch = (int)(s->rowbytes / kBpp);
    v.in16f = 0;
    v.aW = ctx.src->width;
    v.aH = ctx.src->height;
    v.bW = b->width;
    v.bH = b->height;
    v.sW = sw;
    v.sH = sh;
    v.hasB = ctx.src2 ? 1 : 0;
    v.margin = m;
    v.layerX0 = (float)rec.out_rect.left;
    v.layerY0 = (float)rec.out_rect.top;
    v.ax0 = v.layerX0 - (float)ctx.origin_x;
    v.ay0 = v.layerY0 - (float)ctx.origin_y;
    v.bx0 = v.layerX0 - (float)(ctx.src2 ? ctx.origin2_x : ctx.origin_x);
    v.by0 = v.layerY0 - (float)(ctx.src2 ? ctx.origin2_y : ctx.origin_y);
    v.h = r.h;
    v.line = r.line;
    v.offset = r.offset;
    v.lr = r.lc[0];
    v.lg = r.lc[1];
    v.lb = r.lc[2];
    aegl::GpuDispatch d[1];
    d[0] = {"MrdFilmRollComp", (unsigned)sw, (unsigned)sh, {ctx.src, b, s, nullptr}, 3, &v, sizeof(v)};
    err = aegl::GpuRun(ctx, d, 1);
    if (!err) {
        aegl::GpuCtx sub = ctx;
        sub.src = s;
        sub.origin_x = m;
        sub.origin_y = m;
        sub.src2 = nullptr;
        err = aegl::RunGatherGpu(sub, DecodeDamage(rec));
    }
    const PF_Err e2 = aegl::GpuDisposeWorld(ctx, s);
    return err ? err : e2;
}

}  // namespace fx_film_roll
