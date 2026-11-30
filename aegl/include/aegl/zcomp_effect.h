// Effect-side helpers for depth compositing (mrd/zcomp.h): A is this layer,
// B the first layer param (ctx.src2), Depth A / Depth B the aux layers
// (ctx.aux[0], ctx.aux[1]). CPU run, and the GPU pair MrdZMask (depth maps ->
// a dst-sized matte world) then MrdZComp (A, B, matte -> dst).
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/zcomp.h"
#include "mrd_kernel_values.h"

namespace aegl {

template <class P>
PF_Err ZCompCpuDepth(const CpuCtx& ctx, const mrd::ZCompArgs& a) {
    auto view = [](PF_EffectWorld* w) { return w ? SrcView<P>(w) : mrd::ConstView<P>{}; };
    mrd::ZCompRender(SrcView<P>(ctx.src), view(ctx.src2), view(ctx.aux[0]), view(ctx.aux[1]), DstView<P>(ctx.dst),
                     a);
    return PF_Err_NONE;
}

inline PF_Err RunZCompCpu(const CpuCtx& ctx, mrd::ZCompArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin_b_x = ctx.origin2_x;
    a.origin_b_y = ctx.origin2_y;
    a.origin_da_x = ctx.aux_origin_x[0];
    a.origin_da_y = ctx.aux_origin_y[0];
    a.origin_db_x = ctx.aux_origin_x[1];
    a.origin_db_y = ctx.aux_origin_y[1];
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return ZCompCpuDepth<mrd::Px8>(ctx, a);
        case PF_PixelFormat_ARGB64:
            return ZCompCpuDepth<mrd::Px16>(ctx, a);
        case PF_PixelFormat_ARGB128:
            return ZCompCpuDepth<mrd::PxF>(ctx, a);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunZCompGpu(const GpuCtx& ctx, const mrd::ZCompArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int dw = ctx.dst->width, dh = ctx.dst->height;
    PF_EffectWorld* m = nullptr;
    PF_Err err = GpuCreateWorld(ctx, dw, dh, &m);
    if (!err) {
        // Absent inputs get placeholders (never read: the has flags are 0).
        const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;
        const PF_EffectWorld* da = ctx.aux[0] ? ctx.aux[0] : ctx.src;
        const PF_EffectWorld* db = ctx.aux[1] ? ctx.aux[1] : ctx.src;
        mrd::MrdZCompValues v;
        v.aPitch = (int)(ctx.src->rowbytes / kBpp);
        v.bPitch = (int)(b->rowbytes / kBpp);
        v.daPitch = (int)(da->rowbytes / kBpp);
        v.dbPitch = (int)(db->rowbytes / kBpp);
        v.mPitch = (int)(m->rowbytes / kBpp);
        v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
        v.in16f = 0;
        v.aW = ctx.src->width;
        v.aH = ctx.src->height;
        v.bW = b->width;
        v.bH = b->height;
        v.daW = da->width;
        v.daH = da->height;
        v.dbW = db->width;
        v.dbH = db->height;
        v.dstW = dw;
        v.dstH = dh;
        v.offX = ctx.origin_x;
        v.offY = ctx.origin_y;
        v.offBX = ctx.origin2_x;
        v.offBY = ctx.origin2_y;
        v.offDaX = ctx.aux_origin_x[0];
        v.offDaY = ctx.aux_origin_y[0];
        v.offDbX = ctx.aux_origin_x[1];
        v.offDbY = ctx.aux_origin_y[1];
        v.hasB = ctx.src2 ? 1 : 0;
        v.hasDa = ctx.aux[0] ? 1 : 0;
        v.hasDb = ctx.aux[1] ? 1 : 0;
        v.invert = a.invert;
        v.show = a.show;
        v.offset = a.offset;
        v.soft = a.soft;
        GpuDispatch d[2];
        d[0] = {"MrdZMask", (unsigned)dw, (unsigned)dh, {da, db, m, nullptr}, 3, &v, sizeof(v)};
        d[1] = {"MrdZComp", (unsigned)dw, (unsigned)dh, {ctx.src, b, m, ctx.dst}, 4, &v, sizeof(v)};
        err = GpuRun(ctx, d, 2);
    }
    const PF_Err e2 = m ? GpuDisposeWorld(ctx, m) : PF_Err_NONE;
    return err ? err : e2;
}

}  // namespace aegl
