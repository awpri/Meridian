// Effect-side helpers for the zap-fan engine (mrd/zapfan.h): this layer is
// the background, the object is the first layer param (ctx.src2). CPU run,
// and the GPU pair MrdZapFanPoints (one thread per bolt -> a 1-row world of
// edge points) then MrdZapFan (the pixels). Hosts pad globally (the edge
// search sees the whole object layer) and clip the output to the layer.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/zapfan.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunZapFanCpu(const CpuCtx& ctx, mrd::ZapFanArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::ZapFanRender(SrcView<mrd::Px8>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px8>(ctx.src2) : mrd::ConstView<mrd::Px8>{},
                              DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::ZapFanRender(SrcView<mrd::Px16>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px16>(ctx.src2) : mrd::ConstView<mrd::Px16>{},
                              DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::ZapFanRender(SrcView<mrd::PxF>(ctx.src),
                              ctx.src2 ? SrcView<mrd::PxF>(ctx.src2) : mrd::ConstView<mrd::PxF>{},
                              DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunZapFanGpu(const GpuCtx& ctx, const mrd::ZapFanArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int n = a.n < 1 ? 1 : (a.n > mrd::kZapFanMax ? mrd::kZapFanMax : a.n);
    PF_EffectWorld* pts = nullptr;
    PF_Err err = GpuCreateWorld(ctx, n, 1, &pts);
    if (!err) {
        const PF_EffectWorld* obj = ctx.src2 ? ctx.src2 : ctx.src;  // placeholder when absent (hasObj 0)
        mrd::MrdZapFanValues v;
        v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
        v.objPitch = (int)(obj->rowbytes / kBpp);
        v.pPitch = (int)(pts->rowbytes / kBpp);
        v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
        v.in16f = 0;
        v.srcW = ctx.src->width;
        v.srcH = ctx.src->height;
        v.objW = obj->width;
        v.objH = obj->height;
        v.dstW = ctx.dst->width;
        v.dstH = ctx.dst->height;
        v.offX = ctx.origin_x;
        v.offY = ctx.origin_y;
        v.ox0 = (int)a.layer_x0 - ctx.origin2_x;
        v.oy0 = (int)a.layer_y0 - ctx.origin2_y;
        v.hasObj = ctx.src2 ? 1 : 0;
        v.mode = a.mode;
        v.n = n;
        v.useLuma = a.use_luma;
        v.blur = a.blur;
        v.gx = a.gx;
        v.gy = a.gy;
        v.lw = a.lw;
        v.lh = a.lh;
        v.oct = a.oct;
        v.only = a.only;
        v.show = a.show;
        v.salt = (int)a.salt;
        v.thr = a.thr;
        v.px = a.px;
        v.py = a.py;
        v.len = a.len;
        v.spread = a.spread;
        v.amp = a.amp;
        v.cell = a.cell;
        v.tau = a.tau;
        v.gain = a.gain;
        v.wc = a.wc;
        v.wg = a.wg;
        v.ci = a.ci;
        v.gi = a.gi;
        v.colR = a.col[0];
        v.colG = a.col[1];
        v.colB = a.col[2];
        v.layerX0 = a.layer_x0;
        v.layerY0 = a.layer_y0;
        GpuDispatch d[2];
        d[0] = {"MrdZapFanPoints", (unsigned)n, 1u, {obj, pts, nullptr, nullptr}, 2, &v, sizeof(v)};
        d[1] = {"MrdZapFan", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, obj, pts, ctx.dst}, 4,
                &v, sizeof(v)};
        err = GpuRun(ctx, d, 2);
    }
    const PF_Err e2 = pts ? GpuDisposeWorld(ctx, pts) : PF_Err_NONE;
    return err ? err : e2;
}

}  // namespace aegl
