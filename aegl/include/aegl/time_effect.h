// Effect-side helpers for the time engine (mrd/timeops.h) on aegl's TimeOp
// machinery: the effect's frames hook picks the frame offsets (Recipe::
// frame_offset), its decode fills TimeArgs::f[k] for frame k (weights,
// transforms, selector values), and these helpers bind the checked-out
// FrameSet (origins, world placement) and run the CPU fold or the GPU passes:
// MrdTimeInit -> MrdTimeStep x n (ping-pong accumulators) -> MrdTimeFinal.
// Worlds per Step: the frame, the accumulator in, an aux world (the map layer
// for selector modes, the current frame for diff) and the accumulator out.
#pragma once

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/timeops.h"
#include "mrd_kernel_values.h"

namespace aegl {

// Frame placement from the FrameSet (call after the effect's decode).
inline void TimeBind(mrd::TimeArgs& a, const FrameSet* fs) {
    const int n = fs ? (fs->n < a.n ? fs->n : a.n) : 0;
    a.n = n;
    for (int k = 0; k < n; ++k) {
        a.f[k].origin_x = fs->origin_x[k];
        a.f[k].origin_y = fs->origin_y[k];
        a.f[k].world_x0 = a.layer_x0 - (float)fs->origin_x[k];
        a.f[k].world_y0 = a.layer_y0 - (float)fs->origin_y[k];
    }
}

template <class P>
PF_Err TimeCpuDepth(const CpuCtx& ctx, const mrd::TimeArgs& a) {
    mrd::ConstView<P> frames[mrd::kTimeMaxFrames];
    for (int k = 0; k < a.n; ++k)
        if (ctx.frames && ctx.frames->world[k]) frames[k] = SrcView<P>(ctx.frames->world[k]);
    mrd::TimeRender(SrcView<P>(ctx.src), frames, ctx.src2 ? SrcView<P>(ctx.src2) : mrd::ConstView<P>{},
                    DstView<P>(ctx.dst), a);
    return PF_Err_NONE;
}

inline PF_Err RunTimeCpu(const CpuCtx& ctx, mrd::TimeArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    TimeBind(a, ctx.frames);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return TimeCpuDepth<mrd::Px8>(ctx, a);
        case PF_PixelFormat_ARGB64:
            return TimeCpuDepth<mrd::Px16>(ctx, a);
        case PF_PixelFormat_ARGB128:
            return TimeCpuDepth<mrd::PxF>(ctx, a);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

// flow: a dst-aligned world whose (.z, .y) are a motion vector per pixel (lens_on 2), read
// through the aux slot (no map layer then).
inline PF_Err RunTimeGpu(const GpuCtx& ctx, mrd::TimeArgs a, const PF_EffectWorld* flow = nullptr) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    TimeBind(a, ctx.frames);
    const int dw = ctx.dst->width, dh = ctx.dst->height;
    PF_EffectWorld* acc[2] = {nullptr, nullptr};
    PF_Err err = GpuCreateWorld(ctx, dw, dh, &acc[0]);
    if (!err) err = GpuCreateWorld(ctx, dw, dh, &acc[1]);
    if (!err) {
        // Aux world: the map layer (selector modes) or the current frame (diff,
        // bilateral: their Step compares each frame with it).
        const bool diff = a.op == mrd::kToDiff || a.op == mrd::kToBilateral;
        const PF_EffectWorld* aux = flow ? flow : (diff ? ctx.src : (ctx.src2 ? ctx.src2 : ctx.src));
        mrd::MrdTimeValues base;
        base.curPitch = (int)(ctx.src->rowbytes / kBpp);
        base.frmPitch = base.curPitch;
        base.auxPitch = (int)(aux->rowbytes / kBpp);
        base.accPitch = (int)(acc[0]->rowbytes / kBpp);
        base.outPitch = (int)(ctx.dst->rowbytes / kBpp);
        base.in16f = 0;
        base.curW = ctx.src->width;
        base.curH = ctx.src->height;
        base.frmW = 0;
        base.frmH = 0;
        base.auxW = aux->width;
        base.auxH = aux->height;
        base.dstW = dw;
        base.dstH = dh;
        base.offX = ctx.origin_x;
        base.offY = ctx.origin_y;
        base.fOffX = 0;
        base.fOffY = 0;
        base.aOffX = flow ? 0 : (diff ? ctx.origin_x : ctx.origin2_x);
        base.aOffY = flow ? 0 : (diff ? ctx.origin_y : ctx.origin2_y);
        base.hasFrame = 0;
        base.hasAux = (flow || diff) ? 1 : (ctx.src2 ? 1 : 0);
        base.op = a.op;
        base.selMode = a.sel_mode;
        base.affine = 0;
        base.outMode = a.out_mode;
        base.lensOn = a.lens_on;
        base.bubN = 0;
        base.lens = 0.f;
        base.bub = 0.f;
        base.bubCx = 0.f;
        base.bubCy = 0.f;
        base.bubR = 1.f;
        base.w0 = base.w1 = base.w2 = base.w3 = 1.f;
        base.m0 = 1.f; base.m1 = 0.f; base.m2 = 0.f; base.m3 = 0.f; base.m4 = 1.f; base.m5 = 0.f;
        base.sel = 0.f;
        base.worldX0 = 0.f;
        base.worldY0 = 0.f;
        base.layerX0 = a.layer_x0;
        base.layerY0 = a.layer_y0;
        base.lh = a.lh;
        base.curWt = a.cur_w;
        base.norm = a.norm;
        base.mix = a.mix;
        base.selScale = a.sel_scale;
        base.selBias = a.sel_bias;
        base.thr = a.thr;
        base.soft = a.soft;
        base.tintR = a.tint[0];
        base.tintG = a.tint[1];
        base.tintB = a.tint[2];
        mrd::MrdTimeValues v[mrd::kTimeMaxFrames + 2];
        GpuDispatch d[mrd::kTimeMaxFrames + 2];
        int nd = 0;
        v[nd] = base;
        d[nd] = {"MrdTimeInit", (unsigned)dw, (unsigned)dh, {ctx.src, aux, acc[0], nullptr}, 3, &v[nd], sizeof(v[nd])};
        ++nd;
        int cur = 0;
        for (int k = 0; k < a.n; ++k) {
            const PF_EffectWorld* fw = (ctx.frames && ctx.frames->world[k]) ? ctx.frames->world[k] : nullptr;
            const mrd::TimeFrame& t = a.f[k];
            v[nd] = base;
            v[nd].hasFrame = fw ? 1 : 0;
            if (!fw) fw = ctx.src;  // placeholder
            v[nd].frmPitch = (int)(fw->rowbytes / kBpp);
            v[nd].frmW = fw->width;
            v[nd].frmH = fw->height;
            v[nd].fOffX = t.origin_x;
            v[nd].fOffY = t.origin_y;
            v[nd].affine = t.affine;
            v[nd].bubN = t.bub_n;
            v[nd].lens = t.lens;
            v[nd].bub = t.bub;
            v[nd].bubCx = t.bub_cx;
            v[nd].bubCy = t.bub_cy;
            v[nd].bubR = t.bub_r;
            v[nd].w0 = t.w[0];
            v[nd].w1 = t.w[1];
            v[nd].w2 = t.w[2];
            v[nd].w3 = t.w[3];
            v[nd].m0 = t.m[0]; v[nd].m1 = t.m[1]; v[nd].m2 = t.m[2];
            v[nd].m3 = t.m[3]; v[nd].m4 = t.m[4]; v[nd].m5 = t.m[5];
            v[nd].sel = t.sel;
            v[nd].worldX0 = t.world_x0;
            v[nd].worldY0 = t.world_y0;
            d[nd] = {"MrdTimeStep", (unsigned)dw, (unsigned)dh, {fw, acc[cur], aux, acc[1 - cur]}, 4, &v[nd],
                     sizeof(v[nd])};
            ++nd;
            cur = 1 - cur;
        }
        v[nd] = base;
        d[nd] = {"MrdTimeFinal", (unsigned)dw, (unsigned)dh, {ctx.src, acc[cur], ctx.dst, nullptr}, 3, &v[nd],
                 sizeof(v[nd])};
        ++nd;
        err = GpuRun(ctx, d, nd);
    }
    PF_Err e2 = PF_Err_NONE;
    for (PF_EffectWorld* w : acc) {
        if (!w) continue;
        const PF_Err de = GpuDisposeWorld(ctx, w);
        if (!e2) e2 = de;
    }
    return err ? err : e2;
}

// ---------------------------------------------------------------- deflicker (TimeGain)

// The matte world the args name (null: none -> matte_mode 0), and its origin.
// With the matte's layer slot also checked out per frame (EffectDesc::
// time_layers), frame k is weighted by its own matte (frame_mattes).
template <class CTX>
inline const PF_EffectWorld* TimeGainMatte(const CTX& ctx, mrd::TimeGainArgs& a) {
    const PF_EffectWorld* m = a.matte_mode == 0 ? nullptr : (a.matte_aux != 0 ? ctx.aux[0] : ctx.src2);
    a.matte_x = m ? (a.matte_aux != 0 ? ctx.aux_origin_x[0] : ctx.origin2_x) : 0;
    a.matte_y = m ? (a.matte_aux != 0 ? ctx.aux_origin_y[0] : ctx.origin2_y) : 0;
    if (!m) a.matte_mode = 0;
    const int slot = a.matte_aux != 0 ? 1 : 0;
    a.frame_mattes = (m && ctx.frames && (ctx.frames->layer_mask & (1 << slot))) ? 1 : 0;
    for (int k = 0; a.frame_mattes && k < a.n; ++k) {
        a.fm_x[k] = ctx.frames->layer_origin_x[slot][k];
        a.fm_y[k] = ctx.frames->layer_origin_y[slot][k];
    }
    return m;
}

// Frame k's matte world (null: none at that time) when frame_mattes is on.
template <class CTX>
inline const PF_EffectWorld* TimeGainFrameMatte(const CTX& ctx, const mrd::TimeGainArgs& a, int k) {
    return a.frame_mattes ? ctx.frames->layer[a.matte_aux != 0 ? 1 : 0][k] : nullptr;
}

inline void TimeGainBind(mrd::TimeGainArgs& a, const FrameSet* fs) {
    const int n = fs ? (fs->n < a.n ? fs->n : a.n) : 0;
    a.n = a.ref_map != 0 ? 0 : n;
    for (int k = 0; k < a.n; ++k) {
        a.f_origin_x[k] = fs->origin_x[k];
        a.f_origin_y[k] = fs->origin_y[k];
    }
}

template <class P>
PF_Err TimeGainCpuDepth(const CpuCtx& ctx, const mrd::TimeGainArgs& a, const PF_EffectWorld* matte) {
    mrd::ConstView<P> frames[mrd::kTimeMaxFrames];
    for (int k = 0; k < a.n; ++k)
        if (ctx.frames && ctx.frames->world[k]) frames[k] = SrcView<P>(ctx.frames->world[k]);
    mrd::ConstView<P> fms[mrd::kTimeMaxFrames];
    for (int k = 0; a.frame_mattes && k < a.n; ++k) {
        const PF_EffectWorld* w = TimeGainFrameMatte(ctx, a, k);
        if (w) fms[k] = SrcView<P>(w);
    }
    mrd::TimeGainRender(SrcView<P>(ctx.src), frames, ctx.src2 ? SrcView<P>(ctx.src2) : mrd::ConstView<P>{},
                        DstView<P>(ctx.dst), a, matte ? SrcView<P>(matte) : mrd::ConstView<P>{},
                        a.frame_mattes ? fms : nullptr);
    return PF_Err_NONE;
}

inline PF_Err RunTimeGainCpu(const CpuCtx& ctx, mrd::TimeGainArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    TimeGainBind(a, ctx.frames);
    const PF_EffectWorld* matte = TimeGainMatte(ctx, a);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return TimeGainCpuDepth<mrd::Px8>(ctx, a, matte);
        case PF_PixelFormat_ARGB64:
            return TimeGainCpuDepth<mrd::Px16>(ctx, a, matte);
        case PF_PixelFormat_ARGB128:
            return TimeGainCpuDepth<mrd::PxF>(ctx, a, matte);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

// Passes: MrdTimeGrid(current, w = 1) -> cur grid; MrdTimeGrid(current, w =
// cur_w) or (map, w = 1) -> ref grid, then + MrdTimeGrid(frame k) each
// (ping-pong); MrdTimeGainApply(current, ref grid, cur grid).
inline PF_Err RunTimeGainGpu(const GpuCtx& ctx, mrd::TimeGainArgs a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    TimeGainBind(a, ctx.frames);
    const PF_EffectWorld* matte = TimeGainMatte(ctx, a);
    PF_EffectWorld* g[3] = {nullptr, nullptr, nullptr};  // cur grid, ref ping, ref pong
    PF_Err err = PF_Err_NONE;
    for (int i = 0; i < 3 && !err; ++i) err = GpuCreateWorld(ctx, a.gx, a.gy, &g[i]);
    if (!err) {
        mrd::MrdTimeGainValues base;
        base.imgPitch = 0;
        base.accPitch = (int)(g[0]->rowbytes / kBpp);
        base.curPitch = (int)(ctx.src->rowbytes / kBpp);
        base.outPitch = (int)(ctx.dst->rowbytes / kBpp);
        base.in16f = 0;
        base.imgW = 0;
        base.imgH = 0;
        base.curW = ctx.src->width;
        base.curH = ctx.src->height;
        base.dstW = ctx.dst->width;
        base.dstH = ctx.dst->height;
        base.offX = ctx.origin_x;
        base.offY = ctx.origin_y;
        base.gx = a.gx;
        base.gy = a.gy;
        base.init = 1;
        base.hasImg = 1;
        base.perChannel = a.per_channel;
        base.worldX0 = 0.f;
        base.worldY0 = 0.f;
        base.lw = a.lw;
        base.lh = a.lh;
        base.layerX0 = a.layer_x0;
        base.layerY0 = a.layer_y0;
        base.w = 1.f;
        base.norm = 1.f;
        base.gMin = a.gmin;
        base.gMax = a.gmax;
        base.strength = a.strength;
        base.mPitch = matte ? (int)(matte->rowbytes / kBpp) : 0;
        base.mW = matte ? matte->width : 0;
        base.mH = matte ? matte->height : 0;
        base.mMode = a.matte_mode;
        base.mX0 = a.layer_x0 - (float)a.matte_x;
        base.mY0 = a.layer_y0 - (float)a.matte_y;
        mrd::MrdTimeGainValues v[mrd::kTimeMaxFrames + 4];
        GpuDispatch d[mrd::kTimeMaxFrames + 4];
        int nd = 0;
        // own: this image is weighted by its own matte mw (frame_mattes; null = none at that
        // time: every weight 0, the frame drops out) whose coord of dst(0,0) is (mox, moy).
        auto grid = [&](const PF_EffectWorld* img, bool has, int ox, int oy, float w, bool init, PF_EffectWorld* in,
                        PF_EffectWorld* out, bool own, const PF_EffectWorld* mw, int mox, int moy) {
            v[nd] = base;
            if (own) {
                v[nd].mPitch = mw ? (int)(mw->rowbytes / kBpp) : 0;
                v[nd].mW = mw ? mw->width : 0;
                v[nd].mH = mw ? mw->height : 0;
                v[nd].mX0 = a.layer_x0 - (float)mox;
                v[nd].mY0 = a.layer_y0 - (float)moy;
            }
            v[nd].imgPitch = (int)(img->rowbytes / kBpp);
            v[nd].imgW = img->width;
            v[nd].imgH = img->height;
            v[nd].hasImg = has ? 1 : 0;
            v[nd].worldX0 = a.layer_x0 - (float)ox;
            v[nd].worldY0 = a.layer_y0 - (float)oy;
            v[nd].w = w;
            v[nd].init = init ? 1 : 0;
            const PF_EffectWorld* mworld = own ? (mw ? mw : img) : (matte ? matte : img);
            d[nd] = {"MrdTimeGrid", (unsigned)a.gx, (unsigned)a.gy, {img, in, out, mworld}, 4, &v[nd], sizeof(v[nd])};
            ++nd;
        };
        grid(ctx.src, true, ctx.origin_x, ctx.origin_y, 1.f, true, g[0], g[0], false, nullptr, 0, 0);
        int cur = 1;
        if (a.ref_map != 0) {
            const PF_EffectWorld* m = ctx.src2 ? ctx.src2 : ctx.src;
            grid(m, ctx.src2 != nullptr, ctx.origin2_x, ctx.origin2_y, 1.f, true, g[1], g[1], false, nullptr, 0, 0);
        } else {
            grid(ctx.src, true, ctx.origin_x, ctx.origin_y, a.cur_w, true, g[1], g[1], false, nullptr, 0, 0);
            for (int k = 0; k < a.n; ++k) {
                const PF_EffectWorld* fw = (ctx.frames && ctx.frames->world[k]) ? ctx.frames->world[k] : nullptr;
                grid(fw ? fw : ctx.src, fw != nullptr, a.f_origin_x[k], a.f_origin_y[k], 1.f, false, g[cur], g[3 - cur],
                     a.frame_mattes != 0, TimeGainFrameMatte(ctx, a, k), a.fm_x[k], a.fm_y[k]);
                cur = 3 - cur;
            }
        }
        v[nd] = base;
        v[nd].norm = a.ref_map != 0 ? 1.f : a.norm;
        d[nd] = {"MrdTimeGainApply", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, g[cur], g[0], ctx.dst},
                 4, &v[nd], sizeof(v[nd])};
        ++nd;
        err = GpuRun(ctx, d, nd);
    }
    PF_Err e2 = PF_Err_NONE;
    for (PF_EffectWorld* w : g) {
        if (!w) continue;
        const PF_Err de = GpuDisposeWorld(ctx, w);
        if (!e2) e2 = de;
    }
    return err ? err : e2;
}

}  // namespace aegl
