// Effect-side helpers for the free-lens engine (mrd/freelens.h): CPU run and
// the one-kernel GPU dispatch (MrdFreeLens).
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/freelens.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunFreeLensCpu(const CpuCtx& ctx, mrd::FreeLensArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::FreeLensRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::FreeLensRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::FreeLensRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunFreeLensGpu(const GpuCtx& ctx, const mrd::FreeLensArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    mrd::MrdFreeLensValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.srcW = ctx.src->width;
    v.srcH = ctx.src->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.only = a.only;
    v.lx = a.lx;
    v.ly = a.ly;
    v.px = a.px;
    v.py = a.py;
    v.bright = a.bright;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    for (int k = 0; k < mrd::kLensMaxElements; ++k) {
        const mrd::LensElement& e = a.e[k];
        v.ek[k][0] = e.kind;
        v.ek[k][1] = e.sides;
        const float f[9] = {e.pos, e.size, e.soft, e.inten, e.col[0], e.col[1], e.col[2], e.rot, e.disp};
        for (int j = 0; j < 9; ++j) v.ef[k][j] = f[j];
    }
    GpuDispatch d[1];
    d[0] = {"MrdFreeLens", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, ctx.dst, nullptr, nullptr},
            2, &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
