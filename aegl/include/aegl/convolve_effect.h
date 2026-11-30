// Effect-side helpers for the kernel-layer convolution (mrd/convolve.h): A is
// this layer, K the kernel layer (ctx.src2; a disc when disconnected). The
// pad is global (WarpGlobalPad) so K is checked out whole — K's frame maps to
// the kernel grid — whenever it is no larger than this layer. CPU run and the
// two-pass GPU dispatch: MrdConvolvePrep (n x n weights into a scratch world)
// then MrdConvolve.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/convolve.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunConvolveCpu(const CpuCtx& ctx, mrd::ConvolveArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::ConvolveRender(SrcView<mrd::Px8>(ctx.src),
                                ctx.src2 ? SrcView<mrd::Px8>(ctx.src2) : mrd::ConstView<mrd::Px8>{},
                                DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::ConvolveRender(SrcView<mrd::Px16>(ctx.src),
                                ctx.src2 ? SrcView<mrd::Px16>(ctx.src2) : mrd::ConstView<mrd::Px16>{},
                                DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::ConvolveRender(SrcView<mrd::PxF>(ctx.src),
                                ctx.src2 ? SrcView<mrd::PxF>(ctx.src2) : mrd::ConstView<mrd::PxF>{},
                                DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunConvolveGpu(const GpuCtx& ctx, const mrd::ConvolveArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int r = a.r < 0 ? 0 : (a.r > mrd::kConvolveMaxRadius ? mrd::kConvolveMaxRadius : a.r);
    const int n = 2 * r + 1;
    const PF_EffectWorld* k = ctx.src2 ? ctx.src2 : ctx.src;  // placeholder when disconnected
    PF_EffectWorld* wts = nullptr;
    PF_Err err = GpuCreateWorld(ctx, n, n, &wts);
    if (err) return err;
    mrd::MrdConvolveValues v;
    v.aPitch = (int)(ctx.src->rowbytes / kBpp);
    v.kPitch = (int)(k->rowbytes / kBpp);
    v.wPitch = (int)(wts->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.aW = ctx.src->width;
    v.aH = ctx.src->height;
    v.kW = k->width;
    v.kH = k->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.hasK = ctx.src2 ? 1 : 0;
    v.r = r;
    v.kind = a.kind;
    v.invert = a.invert;
    v.gamma = a.gamma;
    v.gain = a.gain;
    v.mix = a.mix;
    GpuDispatch d[2];
    d[0] = {"MrdConvolvePrep", (unsigned)n, (unsigned)n, {k, wts, nullptr, nullptr}, 2, &v, sizeof(v)};
    d[1] = {"MrdConvolve", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, wts, ctx.dst, nullptr}, 3,
            &v, sizeof(v)};
    err = GpuRun(ctx, d, 2);
    const PF_Err e2 = GpuDisposeWorld(ctx, wts);
    return err ? err : e2;
}

}  // namespace aegl
