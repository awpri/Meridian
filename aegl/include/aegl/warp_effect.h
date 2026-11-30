// Effect-side helpers for Tier-3 warps: the shared decode / pad / dispatch
// plumbing on the warp engine (mrd/warp.h, core/kernels/mrd_warp_device.h),
// so each warp's render.cpp and gpu.cpp is just its map parameters.
//
// Pad policy (why warps check out what they do):
//   * GLOBAL maps (the source point can be anywhere: transform, polar,
//     fisheye, ...) and every Repeat/Mirror edge (wrapping needs the true layer
//     frame) pad by the whole layer, so the checked-out source IS the layer
//     frame the edge policy wraps against.
//   * BOUNDED maps (displacement <= D render px) with Transparent/Hold edges
//     pad by D: every reachable in-layer source point is inside the checkout,
//     and the checkout's outer edge coincides with the layer edge wherever a
//     map can cross it.
// Warps never grow the layer: the clip hook keeps the output on the input.
#pragma once

#include <cmath>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/warp.h"
#include "mrd_kernel_values.h"

namespace aegl {

// Popup value (1-based UI) -> engine edge; Antialias checkbox -> samples/axis.
inline void FillWarpCommon(mrd::WarpCommon& c, const Recipe& rec, double edge_popup,
                           bool antialias) {
    c.layer_x0 = (float)rec.out_rect.left;
    c.layer_y0 = (float)rec.out_rect.top;
    const int e = (int)edge_popup;
    c.edge = (e >= 1 && e <= 4) ? (mrd::WarpEdge)e : mrd::WarpEdge::Transparent;
    c.ss = antialias ? 2 : 1;
}

// Layer frame dims in render space (ROI fallback for degenerate refs).
inline void WarpLayerDims(const Recipe& rec, float* w, float* h) {
    *w = (float)rec.ref_width * rec.dsx;
    *h = (float)rec.ref_height * rec.dsy;
    if (*w < 1.f || *h < 1.f) {
        *w = (float)(rec.in_rect.right - rec.in_rect.left);
        *h = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
}

inline void WarpGlobalPad(const Recipe& rec, int* pad_x, int* pad_y) {
    float w, h;
    WarpLayerDims(rec, &w, &h);
    *pad_x = (int)std::ceil(w) + 2;
    *pad_y = (int)std::ceil(h) + 2;
}

// Bounded pad of `disp` render px (+2 for bilinear), or global for wrapping
// edges.
inline void WarpBoundedPad(const Recipe& rec, float disp_x, float disp_y, double edge_popup,
                           int* pad_x, int* pad_y) {
    const int e = (int)edge_popup;
    if (e == (int)mrd::WarpEdge::Repeat || e == (int)mrd::WarpEdge::Mirror) {
        WarpGlobalPad(rec, pad_x, pad_y);
        return;
    }
    *pad_x = (int)std::ceil(disp_x) + 2;
    *pad_y = (int)std::ceil(disp_y) + 2;
}

inline bool WarpClip(const Recipe&) { return true; }

template <class ARGS>
PF_Err RunWarpCpu(const CpuCtx& ctx, ARGS args,
                  void (*f8)(const mrd::ConstView<mrd::Px8>&, const mrd::View<mrd::Px8>&,
                             const ARGS&),
                  void (*f16)(const mrd::ConstView<mrd::Px16>&, const mrd::View<mrd::Px16>&,
                              const ARGS&),
                  void (*ff)(const mrd::ConstView<mrd::PxF>&, const mrd::View<mrd::PxF>&,
                             const ARGS&)) {
    args.c.src_x0 = args.c.layer_x0 - (float)ctx.origin_x;
    args.c.src_y0 = args.c.layer_y0 - (float)ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            f8(SrcView<mrd::Px8>(ctx.src), DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            f16(SrcView<mrd::Px16>(ctx.src), DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            ff(SrcView<mrd::PxF>(ctx.src), DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline void FillWarpPrefix(mrd::MrdWarpValuesPrefix& v, const GpuCtx& ctx,
                           const mrd::WarpCommon& c) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    v.srcPitch = (int)(ctx.src->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.srcW = ctx.src->width;
    v.srcH = ctx.src->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.layerX0 = c.layer_x0;
    v.layerY0 = c.layer_y0;
    v.srcX0 = c.layer_x0 - (float)ctx.origin_x;
    v.srcY0 = c.layer_y0 - (float)ctx.origin_y;
    v.edge = (int)c.edge;
    v.ss = c.ss;
}

inline PF_Err RunWarpGpu(const GpuCtx& ctx, const char* kernel, const void* values,
                         size_t size) {
    GpuDispatch d[1];
    d[0] = {kernel, (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, values, size};
    return GpuRun(ctx, d, 1);
}

// Degrees -> radians (host-side trig lives in decode, never per pixel).
inline float WarpRad(double deg) { return (float)(deg * 0.017453292519943295); }

}  // namespace aegl
