// Effect-side helpers for the night sky (mrd/nightsky.h): the CPU render per
// depth and the one-kernel GPU dispatch (MrdNightSky; values MrdNightSkyValues).
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/nightsky.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunSkyCpu(const CpuCtx& ctx, mrd::SkyArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::SkyRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::SkyRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::SkyRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunSkyGpu(const GpuCtx& ctx, const mrd::SkyArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    mrd::MrdNightSkyValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.fisheye = a.fisheye;
    v.hide = a.hide;
    v.mode = a.mode;
    v.salt = (int)a.salt;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    for (int k = 0; k < 9; ++k) v.m[k] = a.M[k];
    for (int k = 0; k < 3; ++k) {
        v.u[k] = a.U[k];
        v.upc[k] = a.upc[k];
        v.sky[k] = a.sky[k];
        v.glow[k] = a.glow[k];
        v.ground[k] = a.ground[k];
    }
    v.focal = a.focal;
    v.cx = a.cx;
    v.cy = a.cy;
    v.reach = a.reach;
    v.magLimit = a.mag_limit;
    v.brightness = a.brightness;
    v.size = a.size;
    v.color = a.color;
    v.twinkle = a.twinkle;
    v.tau = a.tau;
    v.extinction = a.extinction;
    v.glowAmount = a.glow_amount;
    v.glowHeight = a.glow_height;
    GpuDispatch d[1];
    d[0] = {"MrdNightSky", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
