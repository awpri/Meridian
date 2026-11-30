// Effect-side helpers for the two-layer blend engine (mrd/blend.h): A is this
// layer, B the layer param (ctx.src2; transparent when disconnected). CPU run
// and the one-kernel GPU dispatch (MrdBlend). Point archetype: no pad.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/blend.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunBlendCpu(const CpuCtx& ctx, mrd::BlendArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::BlendRender(SrcView<mrd::Px8>(ctx.src), ctx.src2 ? SrcView<mrd::Px8>(ctx.src2) : mrd::ConstView<mrd::Px8>{},
                             DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::BlendRender(SrcView<mrd::Px16>(ctx.src),
                             ctx.src2 ? SrcView<mrd::Px16>(ctx.src2) : mrd::ConstView<mrd::Px16>{},
                             DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::BlendRender(SrcView<mrd::PxF>(ctx.src), ctx.src2 ? SrcView<mrd::PxF>(ctx.src2) : mrd::ConstView<mrd::PxF>{},
                             DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunBlendGpu(const GpuCtx& ctx, const mrd::BlendArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;  // placeholder when disconnected
    mrd::MrdBlendValues v;
    v.aPitch = (int)(ctx.src->rowbytes / kBpp);
    v.bPitch = (int)(b->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.aW = ctx.src->width;
    v.aH = ctx.src->height;
    v.bW = b->width;
    v.bH = b->height;
    v.offAX = ctx.origin_x;
    v.offAY = ctx.origin_y;
    v.offBX = ctx.origin2_x;
    v.offBY = ctx.origin2_y;
    v.hasB = ctx.src2 ? 1 : 0;
    v.mode = a.mode;
    v.kind = a.kind;
    v.swap = a.swap;
    v.opacity = a.opacity;
    v.useConst = a.use_const;
    v.k0 = a.k[0];
    v.k1 = a.k[1];
    v.k2 = a.k[2];
    v.adjust = a.adjust;
    v.dA0 = a.darks[0][0];
    v.dA1 = a.darks[0][1];
    v.dA2 = a.darks[0][2];
    v.lA0 = a.lights[0][0];
    v.lA1 = a.lights[0][1];
    v.lA2 = a.lights[0][2];
    v.satA = a.sat[0];
    v.dB0 = a.darks[1][0];
    v.dB1 = a.darks[1][1];
    v.dB2 = a.darks[1][2];
    v.lB0 = a.lights[1][0];
    v.lB1 = a.lights[1][1];
    v.lB2 = a.lights[1][2];
    v.satB = a.sat[1];
    GpuDispatch d[1];
    d[0] = {"MrdBlend", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, b, ctx.dst, nullptr}, 3, &v,
            sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
