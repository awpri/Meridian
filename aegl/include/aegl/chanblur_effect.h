// Effect-side helpers for per-channel separable blurs (mrd/chanblur.h):
// decode fills ChanBlurArgs; the CPU run and the two-pass GPU dispatch (H into
// an intermediate world with a ry-row apron, then V into the output) live
// here. Pad = (rx, ry); Repeat Edge Pixels (Hold) clips the output to the
// layer, Transparent lets the blur grow past it.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/chanblur.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunChanBlurCpu(const CpuCtx& ctx, mrd::ChanBlurArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::ChanBlurRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::ChanBlurRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::ChanBlurRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunChanBlurGpu(const GpuCtx& ctx, const mrd::ChanBlurArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    PF_EffectWorld* inter = nullptr;
    PF_Err err = GpuCreateWorld(ctx, ctx.dst->width, ctx.dst->height + 2 * a.ry, &inter);
    if (err) return err;

    mrd::MrdChanBlurValues h;
    h.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    h.auxPitch = h.srcPitch;
    h.dstPitch = (int)(inter->rowbytes / kBpp);
    h.in16f = 0;
    h.srcW = ctx.src->width;
    h.srcH = ctx.src->height;
    h.auxW = ctx.src->width;
    h.auxH = ctx.src->height;
    h.dstW = inter->width;
    h.dstH = inter->height;
    h.offX = ctx.origin_x;
    h.offY = ctx.origin_y - a.ry;
    h.auxOffX = 0;
    h.auxOffY = 0;
    h.radius = a.rx;
    h.filter = a.filter;
    h.edge = (int)a.edge;
    h.pre = a.pre;
    h.post = a.post;
    h.combine = a.combine;
    h.w0 = a.wx[0];
    h.w1 = a.wx[1];
    h.w2 = a.wx[2];
    h.w3 = a.wx[3];
    h.q0 = a.q[0];
    h.q1 = a.q[1];
    h.q2 = a.q[2];
    h.q3 = a.q[3];
    h.q4 = a.q[4];

    mrd::MrdChanBlurValues v = h;
    v.srcPitch = (int)(inter->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.srcW = inter->width;
    v.srcH = inter->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = 0;
    v.offY = a.ry;  // dst(x, y) reads inter(x, y + ry + k): always in the apron
    v.auxOffX = ctx.origin_x;
    v.auxOffY = ctx.origin_y;
    v.radius = a.ry;
    v.w0 = a.wy[0];
    v.w1 = a.wy[1];
    v.w2 = a.wy[2];
    v.w3 = a.wy[3];

    GpuDispatch d[2];
    d[0] = {"MrdChanBlurH", (unsigned)inter->width, (unsigned)inter->height,
            {ctx.src, inter, nullptr, nullptr}, 2, &h, sizeof(h)};
    d[1] = {"MrdChanBlurV", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {inter, ctx.src, ctx.dst, nullptr}, 3, &v, sizeof(v)};
    err = GpuRun(ctx, d, 2);
    const PF_Err err2 = GpuDisposeWorld(ctx, inter);
    return err ? err : err2;
}

}  // namespace aegl
