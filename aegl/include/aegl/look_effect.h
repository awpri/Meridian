// Effect-side helpers for the look engine (mrd/looks.h): the CPU render per
// depth and the one-kernel GPU dispatch (MrdLookFuse; values MrdLookValues).
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/looks.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunLookCpu(const CpuCtx& ctx, mrd::LookArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::LookRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::LookRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::LookRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunLookGpu(const GpuCtx& ctx, const mrd::LookArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    mrd::MrdLookValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.active = (a.amount != 0.f && (a.look[0] != 0 || a.look[1] != 0 || a.look[2] != 0)) ? 1 : 0;
    v.hostTf = a.host_tf;
    v.lutTf = a.lut_tf;
    v.convert = a.convert;
    for (int k = 0; k < mrd::kLookSlots; ++k) {
        v.look[k] = a.look[k];
        v.mix[k] = a.mix[k];
    }
    v.amount = a.amount;
    for (int k = 0; k < 9; ++k) {
        v.toLut[k] = a.to_lut[k];
        v.toHost[k] = a.to_host[k];
    }
    GpuDispatch d[1];
    d[0] = {"MrdLookFuse", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
