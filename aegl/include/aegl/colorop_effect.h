// Effect-side helpers for color-op effects (mrd/colorops.h): every effect in
// the family is a manifest + a decode that packs its UI into ColorOpArgs; the
// CPU run, GPU value packing and dispatch are shared here. One kernel body
// (core/kernels/mrd_colorops_device.h) serves them all.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/colorops.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline void FillColorOpPlacement(mrd::ColorOpArgs& a, const Recipe& rec) {
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
}

inline PF_Err RunColorOpCpu(const CpuCtx& ctx, mrd::ColorOpArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::ColorOpRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::ColorOpRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::ColorOpRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunColorOpGpu(const GpuCtx& ctx, const mrd::ColorOpArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    mrd::MrdColorOpValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.op = a.op;
    v.i0 = a.i[0];
    v.i1 = a.i[1];
    v.i2 = a.i[2];
    v.i3 = a.i[3];
    v.salt = (int)a.salt;
    for (int k = 0; k < 16; ++k) v.p[k] = a.p[k];
    GpuDispatch d[1];
    d[0] = {"MrdColorOp", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
