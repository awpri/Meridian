// Effect-side helpers for gather filters (mrd/gather.h): decode packs the UI
// into GatherArgs; placement, CPU run, GPU value packing and dispatch are
// shared here. One kernel body (core/kernels/mrd_gather_device.h) serves every
// effect in the family.
//
// Pad / clip policy: each effect's pad hook returns its op's reach in render
// px (+2 for bilinear taps), so the checkout holds every tap that can land in
// the layer. "Repeat Edge Pixels" (Hold) clamps taps to the checkout — which
// is the layer wherever a tap can cross it — and clips the output to the
// input; Transparent lets results grow past the layer by the reach.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/gather.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline void FillGatherPlacement(mrd::GatherArgs& a, const Recipe& rec, bool repeat_edges) {
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    a.edge = repeat_edges ? mrd::WarpEdge::Hold : mrd::WarpEdge::Transparent;
}

// Full-res px -> render px (radius-like lengths use the mean axis scale).
inline float GatherScale(const Recipe& rec) { return 0.5f * (rec.dsx + rec.dsy); }

inline PF_Err RunGatherCpu(const CpuCtx& ctx, mrd::GatherArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::GatherRender(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::GatherRender(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::GatherRender(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline void FillGatherValues(const GpuCtx& ctx, const mrd::GatherArgs& a, mrd::MrdGatherValues& v) {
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
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.edge = (int)a.edge;
    v.op = a.op;
    v.i0 = a.i[0];
    v.i1 = a.i[1];
    v.i2 = a.i[2];
    v.i3 = a.i[3];
    v.salt = (int)a.salt;
    for (int k = 0; k < 32; ++k) v.p[k] = a.p[k];
}

inline PF_Err RunGatherGpu(const GpuCtx& ctx, const mrd::GatherArgs& a) {
    mrd::MrdGatherValues v;
    FillGatherValues(ctx, a, v);
    GpuDispatch d[1];
    d[0] = {"MrdGather", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

// Sparkles (op 26) with a Matte: the layer param (src2), checked out with the
// same pad (mrd::SparklesMatteRender / MrdSparklesMatte).
inline PF_Err RunSparklesMatteCpu(const CpuCtx& ctx, mrd::GatherArgs a, int mchan) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::SparklesMatteRender(SrcView<mrd::Px8>(ctx.src), SrcView<mrd::Px8>(ctx.src2),
                                     DstView<mrd::Px8>(ctx.dst), a, mchan, ctx.origin2_x, ctx.origin2_y);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::SparklesMatteRender(SrcView<mrd::Px16>(ctx.src), SrcView<mrd::Px16>(ctx.src2),
                                     DstView<mrd::Px16>(ctx.dst), a, mchan, ctx.origin2_x, ctx.origin2_y);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::SparklesMatteRender(SrcView<mrd::PxF>(ctx.src), SrcView<mrd::PxF>(ctx.src2),
                                     DstView<mrd::PxF>(ctx.dst), a, mchan, ctx.origin2_x, ctx.origin2_y);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunSparklesMatteGpu(const GpuCtx& ctx, const mrd::GatherArgs& a, int mchan) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    mrd::MrdSparklesMatteValues v;
    FillGatherValues(ctx, a, v.g);
    v.mPitch = (int)(ctx.src2->rowbytes / kBpp);
    v.mW = ctx.src2->width;
    v.mH = ctx.src2->height;
    v.mchan = mchan;
    v.mOffX = ctx.origin2_x;
    v.mOffY = ctx.origin2_y;
    GpuDispatch d[1];
    d[0] = {"MrdSparklesMatte", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.src2, ctx.dst, nullptr}, 3, &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
