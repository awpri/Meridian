// Effect-side helpers for the depth estimation engine (mrd/depth.h): the frame
// window (the current frame and the FrameSet's neighbours at their offsets, as a
// TimeOp checks them out), the CPU run, and the GPU chain
//   MrdDepthDown (x frames) -> MrdDepthTemporal (x frames) -> MrdDepthCue ->
//   MrdDepthSky -> per flow pair: MrdFlowDown / Coarse / Refine, MrdDepthParSmooth /
//   ParStats / ParCell -> MrdDepthRows -> MrdDepthGlobal -> MrdDepthFuse ->
//   MrdDepthGuide -> MrdDepthApply
// over scratch worlds sized by the working grid (about 480 cells on the long
// side, whatever the layer's size). The estimate needs every frame whole (the
// grid, the row statistics and the guided filter never depend on the ROI), so
// effects pad globally (WarpGlobalPad), exactly like the motion-compensated
// time effects.
//
// The depth map can land in the effect's own dst (MRD Depth Estimate) or in a
// plane of the source's size that another engine reads as its depth layer (MRD
// Z Defocus, Depth Source = Estimated): `a.layer_x0/y0` always name the layer
// coordinates of the PLANE's (0, 0), and `a.origin_x/y` where the plane sits in
// the current frame world.
#pragma once

#include <cmath>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "aegl/warp_effect.h"
#include "mrd/depth.h"
#include "mrd/depth_gpu.h"
#include "mrd_kernel_values.h"

namespace aegl {

// The frame offsets the effect asks the host for: -radius .. radius without 0.
inline int DepthFrameOffsets(int radius, int* offsets, int max) {
    int n = 0;
    radius = radius < 0 ? 0 : (radius > 3 ? 3 : radius);
    for (int o = -radius; o <= radius; ++o)
        if (o != 0 && n < max) offsets[n++] = o;
    return n;
}

// Window geometry for `radius`: n = 2 r + 1 slots, the current one at r. DepthBind sets the triangle
// weights 1 - |o| / (r + 1) of the frames that exist.
inline void DepthWindow(mrd::DepthArgs& a, int radius) {
    radius = radius < 0 ? 0 : (radius > 3 ? 3 : radius);
    a.n = 2 * radius + 1;
    a.cur = radius;
}

// The estimator's geometry for a render: the layer frame (render px), the layer coordinates of the render's
// dst(0, 0), and a window of `radius` frames each side.
inline void DepthGeometry(mrd::DepthArgs& a, const Recipe& rec, int radius) {
    float lw, lh;
    WarpLayerDims(rec, &lw, &lh);
    a.lw = lw < 1.f ? 1.f : lw;
    a.lh = lh < 1.f ? 1.f : lh;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    DepthWindow(a, radius);
}

// The estimator with its default settings, as an effect that reads the estimate as a depth layer wants it:
// a far = white (Black Is Near, the Z effects' default Depth Is), full-range, opaque gray plane.
inline mrd::DepthArgs DepthEstimatedDefaults(const Recipe& rec, int radius) {
    mrd::DepthArgs a;
    DepthGeometry(a, rec, radius);
    a.near_is_white = 0;
    return a;
}

// Places the window: the current frame world's (0, 0) at layer (cur_wx0, cur_wy0) and the FrameSet's
// frames at their offsets (their (0, 0) at render_x0 - origin_x, ...: the FrameSet's origins are relative to
// the render's dst(0, 0), whose layer coordinates are render_x0 / render_y0); a slot without pixels gets
// weight 0. slot_frame = the FrameSet index of each slot (-1 = the current frame / none).
inline void DepthBind(mrd::DepthArgs& a, const FrameSet* fs, float render_x0, float render_y0, float cur_wx0,
                      float cur_wy0, int* slot_frame) {
    const int radius = a.cur;
    for (int k = 0; k < mrd::kDepthMaxFrames; ++k) {
        slot_frame[k] = -1;
        a.tw[k] = 0.f;
        a.wx0[k] = 0.f;
        a.wy0[k] = 0.f;
    }
    a.tw[a.cur] = 1.f;
    a.wx0[a.cur] = cur_wx0;
    a.wy0[a.cur] = cur_wy0;
    for (int j = 0; fs && j < fs->n && j < kMaxTimeFrames; ++j) {
        const int o = fs->offset[j];
        const int slot = a.cur + o;
        if (slot < 0 || slot >= a.n || slot == a.cur || !fs->world[j]) continue;
        slot_frame[slot] = j;
        a.tw[slot] = 1.f - (float)(o < 0 ? -o : o) / (float)(radius + 1);
        a.wx0[slot] = render_x0 - (float)fs->origin_x[j];
        a.wy0[slot] = render_y0 - (float)fs->origin_y[j];
    }
}

template <class P>
void DepthCpuDepth(const CpuCtx& ctx, const mrd::DepthArgs& a, const int* slot_frame, const mrd::ConstView<P>& cur,
                   const mrd::View<P>& dst, const mrd::DepthBackend* backend = nullptr) {
    mrd::ConstView<P> fr[mrd::kDepthMaxFrames];
    for (int k = 0; k < a.n; ++k) {
        if (k == a.cur)
            fr[k] = cur;
        else if (slot_frame[k] >= 0 && ctx.frames)
            fr[k] = SrcView<P>(ctx.frames->world[slot_frame[k]]);
    }
    mrd::DepthRender(fr, a, dst, backend);
}

// The CPU render of the depth map of the frame window into `dst`, whose pixel (x, y) sits at layer
// (a.layer_x0 + x, a.layer_y0 + y) and at the current frame's (x + a.origin_x, y + a.origin_y). `backend` = the
// estimator (null: the classical one; the neural backend, mrd/depth_net.h, runs the classical one itself when its model
// is not there).
template <class P>
PF_Err DepthRunCpuInto(const CpuCtx& ctx, mrd::DepthArgs a, const mrd::View<P>& dst, float render_x0,
                       float render_y0, const mrd::DepthBackend* backend = nullptr) {
    int slot_frame[mrd::kDepthMaxFrames];
    DepthBind(a, ctx.frames, render_x0, render_y0, a.layer_x0 - (float)a.origin_x, a.layer_y0 - (float)a.origin_y,
              slot_frame);
    DepthCpuDepth<P>(ctx, a, slot_frame, SrcView<P>(ctx.src), dst, backend);
    return PF_Err_NONE;
}

// MRD Depth Estimate's CPU path: the map into the effect's dst.
inline PF_Err RunDepthCpu(const CpuCtx& ctx, mrd::DepthArgs a, const mrd::DepthBackend* backend = nullptr) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return DepthRunCpuInto<mrd::Px8>(ctx, a, DstView<mrd::Px8>(ctx.dst), a.layer_x0, a.layer_y0, backend);
        case PF_PixelFormat_ARGB64:
            return DepthRunCpuInto<mrd::Px16>(ctx, a, DstView<mrd::Px16>(ctx.dst), a.layer_x0, a.layer_y0, backend);
        case PF_PixelFormat_ARGB128:
            return DepthRunCpuInto<mrd::PxF>(ctx, a, DstView<mrd::PxF>(ctx.dst), a.layer_x0, a.layer_y0, backend);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

// ---------------------------------------------------------------- GPU

namespace depth_detail {

// mrd::DepthGpuChain's host backend over After Effects' GPU worlds (BGRA128: 16 bytes a pixel).
struct AeGpu {
    using World = PF_EffectWorld;
    const GpuCtx& ctx;
    int Create(int w, int h, World** out) { return GpuCreateWorld(ctx, w, h, out); }
    int Dispose(World* w) { return GpuDisposeWorld(ctx, w); }
    int Pitch(const World* w) const { return (int)(w->rowbytes / 16); }
    int Width(const World* w) const { return w->width; }
    int Height(const World* w) const { return w->height; }
    void Probe(const char*, const World*) {}
    int Read(const World* w, float* out) { return GpuReadWorld(ctx, w, out); }
    int Write(World* w, const float* in) { return GpuWriteWorld(ctx, w, in); }
    int Run(const mrd::DepthGpuDispatch<World>* d, int count) {
        GpuDispatch out[64];
        if (count > 64) return PF_Err_INTERNAL_STRUCT_DAMAGED;
        for (int i = 0; i < count; ++i) {
            out[i].kernel = d[i].kernel;
            out[i].grid_w = d[i].grid_w;
            out[i].grid_h = d[i].grid_h;
            for (int k = 0; k < 4; ++k) out[i].worlds[k] = d[i].worlds[k];
            out[i].n_worlds = d[i].n_worlds;
            out[i].values = d[i].values;
            out[i].values_size = d[i].values_size;
        }
        return GpuRun(ctx, out, count);
    }
};

}  // namespace depth_detail

// The GPU chain: the depth map of the frame window into `dstw` (a BGRA128 world; pixel (x, y) at layer
// (a.layer_x0 + x, ...) and at srcw's (x + off_x, y + off_y)); `srcw` = the current frame. render_x0/y0 = the
// layer coordinates of the render's dst(0, 0) (the FrameSet's origins are relative to it). `neural` = a neural backend
// (mrd/depth_net.h) whose network is ready: the plan with the host stage in the middle (mrd::DepthGpuChainNeural); null =
// the classical chain, entirely on the device. *estimator <- DepthWork::estimator of the neural run (0 for the classical
// chain).
inline PF_Err RunDepthGpuInto(const GpuCtx& ctx, mrd::DepthArgs a, const PF_EffectWorld* dstw,
                              const PF_EffectWorld* srcw, int off_x, int off_y, float render_x0, float render_y0,
                              const mrd::DepthBackend* neural = nullptr, int* estimator = nullptr) {
    int slot_frame[mrd::kDepthMaxFrames];
    DepthBind(a, ctx.frames, render_x0, render_y0, a.layer_x0 - (float)off_x, a.layer_y0 - (float)off_y, slot_frame);
    const PF_EffectWorld* fw[mrd::kDepthMaxFrames] = {};
    for (int k = 0; k < a.n; ++k) {
        if (k == a.cur)
            fw[k] = srcw;
        else if (slot_frame[k] >= 0 && ctx.frames)
            fw[k] = ctx.frames->world[slot_frame[k]];
    }
    depth_detail::AeGpu be{ctx};
    if (estimator) *estimator = 0;
    if (neural) return (PF_Err)mrd::DepthGpuChainNeural(be, a, fw, dstw, srcw, off_x, off_y, *neural, estimator);
    return (PF_Err)mrd::DepthGpuChain(be, a, fw, dstw, srcw, off_x, off_y);
}

// MRD Depth Estimate's GPU path: the map into the effect's dst.
inline PF_Err RunDepthGpu(const GpuCtx& ctx, mrd::DepthArgs a, const mrd::DepthBackend* neural = nullptr) {
    return RunDepthGpuInto(ctx, a, ctx.dst, ctx.src, ctx.origin_x, ctx.origin_y, a.layer_x0, a.layer_y0, neural);
}

}  // namespace aegl
