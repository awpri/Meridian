// Effect-side helpers for the motion-compensated time effects (mrd/flow.h + the
// time engine): the block-matching motion field between frames 0 and 1 of the
// FrameSet, then the time fold with each frame's tap displaced along it
// (TimeArgs::lens_on 2, TimeFrame::lens = the fraction of the vector).
// CPU: FlowEstimate into a 32f plane, then TimeRender. GPU: MrdFlowDown ->
// Coarse -> Refine -> Smooth -> Field into scratch worlds, then RunTimeGpu with
// the flow world as its aux. The pad is global (every frame whole: the match
// never depends on the ROI).
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "aegl/time_effect.h"
#include "mrd/convert.h"
#include "mrd/flow.h"
#include "mrd_kernel_values.h"

namespace aegl {

// The frames' world placement (call after TimeBind).
inline void FlowBind(mrd::FlowArgs& fa, const mrd::TimeArgs& a) {
    for (int k = 0; k < 2; ++k) {
        fa.wx0[k] = a.f[k].world_x0;
        fa.wy0[k] = a.f[k].world_y0;
    }
    fa.layer_x0 = a.layer_x0;
    fa.layer_y0 = a.layer_y0;
}

template <class P>
PF_Err FlowTimeCpuDepth(const CpuCtx& ctx, const mrd::TimeArgs& a, const mrd::FlowArgs& fa) {
    mrd::ConstView<P> frames[mrd::kTimeMaxFrames];
    for (int k = 0; k < a.n; ++k)
        if (ctx.frames && ctx.frames->world[k]) frames[k] = SrcView<P>(ctx.frames->world[k]);
    const mrd::View<P> dst = DstView<P>(ctx.dst);
    mrd::FloatPlane flow(dst.w, dst.h);
    if (a.lens_on == 2 && a.n >= 2) mrd::FlowEstimate(frames[0], frames[1], fa, flow.view());
    const mrd::ConstView<mrd::PxF> fv = flow.cview();
    mrd::TimeRender(SrcView<P>(ctx.src), frames, ctx.src2 ? SrcView<P>(ctx.src2) : mrd::ConstView<P>{}, dst, a, &fv);
    return PF_Err_NONE;
}

inline PF_Err RunFlowTimeCpu(const CpuCtx& ctx, mrd::TimeArgs a, mrd::FlowArgs fa) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    TimeBind(a, ctx.frames);
    FlowBind(fa, a);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return FlowTimeCpuDepth<mrd::Px8>(ctx, a, fa);
        case PF_PixelFormat_ARGB64:
            return FlowTimeCpuDepth<mrd::Px16>(ctx, a, fa);
        case PF_PixelFormat_ARGB128:
            return FlowTimeCpuDepth<mrd::PxF>(ctx, a, fa);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunFlowTimeGpu(const GpuCtx& ctx, mrd::TimeArgs a, mrd::FlowArgs fa) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    TimeBind(a, ctx.frames);
    const bool use = a.lens_on == 2 && a.n >= 2 && ctx.frames && ctx.frames->world[0] && ctx.frames->world[1];
    if (!use) {  // no pair of frames: no motion (the time engine then reads no vector)
        a.lens_on = 0;
        return RunTimeGpu(ctx, a);
    }
    FlowBind(fa, a);
    const PF_EffectWorld *f0 = ctx.frames->world[0], *f1 = ctx.frames->world[1];
    const int cw = mrd::FlowCoarseW(fa), ch = mrd::FlowCoarseH(fa);
    const int nbx = mrd::FlowBlocksX(fa), nby = mrd::FlowBlocksY(fa);
    const int dw = ctx.dst->width, dh = ctx.dst->height;
    PF_EffectWorld *flow = nullptr, *c0 = nullptr, *c1 = nullptr, *vc = nullptr, *vf = nullptr, *vs = nullptr;
    PF_Err err = GpuCreateWorld(ctx, dw, dh, &flow);
    if (!err) err = GpuCreateWorld(ctx, cw, ch, &c0);
    if (!err) err = GpuCreateWorld(ctx, cw, ch, &c1);
    if (!err) err = GpuCreateWorld(ctx, nbx, nby, &vc);
    if (!err) err = GpuCreateWorld(ctx, nbx, nby, &vf);
    if (!err) err = GpuCreateWorld(ctx, nbx, nby, &vs);
    if (!err) {
        mrd::MrdFlowValues v;
        v.pitch0 = (int)(f0->rowbytes / kBpp);
        v.pitch1 = (int)(f1->rowbytes / kBpp);
        v.pitchC = (int)(c0->rowbytes / kBpp);
        v.pitchV = (int)(vc->rowbytes / kBpp);
        v.pitchO = (int)(flow->rowbytes / kBpp);
        v.in16f = 0;
        v.w0 = f0->width;
        v.h0 = f0->height;
        v.w1 = f1->width;
        v.h1 = f1->height;
        v.cw = cw;
        v.ch = ch;
        v.nbx = nbx;
        v.nby = nby;
        v.block = fa.block;
        v.cr = fa.cr < mrd::kFlowMaxCoarse ? fa.cr : mrd::kFlowMaxCoarse;
        v.lwI = (int)std::ceil(fa.lw);
        v.lhI = (int)std::ceil(fa.lh);
        v.wx0 = (int)fa.wx0[0];
        v.wy0 = (int)fa.wy0[0];
        v.wx1 = (int)fa.wx0[1];
        v.wy1 = (int)fa.wy0[1];
        v.dstW = dw;
        v.dstH = dh;
        v.layerX0 = fa.layer_x0;
        v.layerY0 = fa.layer_y0;
        GpuDispatch d[5];
        d[0] = {"MrdFlowDown", (unsigned)cw, (unsigned)ch, {f0, f1, c0, c1}, 4, &v, sizeof(v)};
        d[1] = {"MrdFlowCoarse", (unsigned)nbx, (unsigned)nby, {c0, c1, vc, nullptr}, 3, &v, sizeof(v)};
        d[2] = {"MrdFlowRefine", (unsigned)nbx, (unsigned)nby, {f0, f1, vc, vf}, 4, &v, sizeof(v)};
        d[3] = {"MrdFlowSmooth", (unsigned)nbx, (unsigned)nby, {vf, vs, nullptr, nullptr}, 2, &v, sizeof(v)};
        d[4] = {"MrdFlowField", (unsigned)dw, (unsigned)dh, {vs, flow, nullptr, nullptr}, 2, &v, sizeof(v)};
        err = GpuRun(ctx, d, 5);
    }
    if (!err) err = RunTimeGpu(ctx, a, flow);
    PF_Err e2 = PF_Err_NONE;
    PF_EffectWorld* const made[6] = {vs, vf, vc, c1, c0, flow};
    for (PF_EffectWorld* w : made) {
        if (!w) continue;
        const PF_Err de = GpuDisposeWorld(ctx, w);
        if (!e2) e2 = de;
    }
    return err ? err : e2;
}

}  // namespace aegl
