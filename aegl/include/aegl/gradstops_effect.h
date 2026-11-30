// Effect-side helpers for the multi-stop gradient engine (mrd/gradstops.h): the
// CPU run and the one-kernel GPU dispatch (MrdGradStops). The effect's decode
// packs its params and the Recipe's decoded stop set into GradStopsArgs.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/gradstops_render.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunGradStopsCpu(const CpuCtx& ctx, mrd::GradStopsArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::GradStopsRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::GradStopsRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::GradStopsRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline void FillGradStopsValues(const GpuCtx& ctx, const mrd::GradStopsArgs& a, mrd::MrdGradStopsValues& v) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.srcW = ctx.src->width;
    v.srcH = ctx.src->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.shape = a.shape;
    v.repeat = a.repeat;
    v.smooth = a.smooth;
    v.n = a.stops.n;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.sx = a.sx;
    v.sy = a.sy;
    v.ex = a.ex;
    v.ey = a.ey;
    v.opacity = a.opacity;
    v.dither = a.dither;
    for (int k = 0; k < mrd::kMaxGradStops; ++k) {  // the tail repeats the last stop (defined contents)
        v.st[k][0] = a.stops.s[k].pos;
        v.st[k][1] = a.stops.s[k].r;
        v.st[k][2] = a.stops.s[k].g;
        v.st[k][3] = a.stops.s[k].b;
        v.st[k][4] = a.stops.s[k].a;
    }
}

inline PF_Err RunGradStopsGpu(const GpuCtx& ctx, const mrd::GradStopsArgs& a) {
    mrd::MrdGradStopsValues v;
    FillGradStopsValues(ctx, a, v);
    GpuDispatch d[1];
    d[0] = {"MrdGradStops", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, ctx.dst, nullptr, nullptr},
            2, &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
