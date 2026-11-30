// Effect-side helpers for stabilization v1 / v2 (mrd/stabilize.h) on aegl's
// TimeOp machinery: the effect's frames hook picks the neighbor offsets, its
// decode sets each frame's path weight; StabBind places the checked-out
// FrameSet (a missing world gets weight 0). GPU chain, per frame k: MrdStabSad
// (one thread per candidate offset -> the S world; v2: the four quarter
// tables) and MrdStabPick (one thread: the minimum + sub-pixel step -> D
// pixel k: dx, dy, weight; v2: four more for the quarters -> D pixels
// n + 4k + q); then MrdStabFit (D -> the path in the 1 x 1 P world) and
// MrdStabApply (current + P -> dst). The pad
// is global (WarpGlobalPad): every frame is checked out whole, so the match
// never depends on the ROI.
// Analyzed motion source (StabArgs::preset: the path read from the analysis on the host): MrdStabSig computes the
// current frame's 16 signature codes on the device; with StabArgs::sig_check the frame is compared with the stored
// signature there (MrdStabSad / MrdStabPick / MrdStabFit, core/kernels/mrd_stab_device.h): a frame that still matches
// skips the search and MrdStabFit writes the given path; one that does not is matched live as in Live. Without
// sig_check (and so without neighbour frames) MrdStabFit writes the given path outright.
#pragma once

#include <cstdint>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/stabilize.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline void StabBind(mrd::StabArgs& a, const FrameSet* fs) {
    const int n = fs ? (fs->n < a.n ? fs->n : a.n) : 0;
    a.n = n;
    for (int k = 0; k < n; ++k) {
        a.f_origin_x[k] = fs->origin_x[k];
        a.f_origin_y[k] = fs->origin_y[k];
        if (!fs->world[k]) a.w[k] = 0.f;
    }
}

template <class P>
PF_Err StabCpuDepth(const CpuCtx& ctx, const mrd::StabArgs& a) {
    mrd::ConstView<P> frames[mrd::kTimeMaxFrames];
    for (int k = 0; k < a.n; ++k)
        if (ctx.frames && ctx.frames->world[k]) frames[k] = SrcView<P>(ctx.frames->world[k]);
    mrd::StabRender(SrcView<P>(ctx.src), frames, DstView<P>(ctx.dst), a);
    return PF_Err_NONE;
}

inline PF_Err RunStabCpu(const CpuCtx& ctx, mrd::StabArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    StabBind(a, ctx.frames);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return StabCpuDepth<mrd::Px8>(ctx, a);
        case PF_PixelFormat_ARGB64:
            return StabCpuDepth<mrd::Px16>(ctx, a);
        case PF_PixelFormat_ARGB128:
            return StabCpuDepth<mrd::PxF>(ctx, a);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

// The 8 signature bytes as two little-endian ints (the kernels' view; nibble c of lo / hi = cell c / 8 + c).
inline void StabSigWords(const mrd::StabArgs& a, int* lo, int* hi) {
    uint32_t l = 0, h = 0;
    for (int i = 0; i < 4; ++i) {
        l |= (uint32_t)a.sig[i] << (8 * i);
        h |= (uint32_t)a.sig[4 + i] << (8 * i);
    }
    *lo = (int)l;
    *hi = (int)h;
}

inline PF_Err RunStabGpu(const GpuCtx& ctx, mrd::StabArgs a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    StabBind(a, ctx.frames);
    const bool preset = a.preset != 0;
    const bool check = preset && a.sig_check != 0;
    if (preset && !check) a.n = 0;  // the given path is used outright: no neighbour is read
    const int r = mrd::StabRadius(a);
    const int ns = 2 * r + 1;
    const int cx0 = (int)a.layer_x0 - a.origin_x, cy0 = (int)a.layer_y0 - a.origin_y;
    const int regions = a.motion == 2 ? 4 : 1;
    int sig_lo = 0, sig_hi = 0;
    StabSigWords(a, &sig_lo, &sig_hi);
    PF_EffectWorld *sad = nullptr, *dw = nullptr, *pw = nullptr, *gw = nullptr;
    PF_Err err = GpuCreateWorld(ctx, ns, ns, &sad);
    if (!err) err = GpuCreateWorld(ctx, a.n > 0 ? a.n * (regions == 4 ? 5 : 1) : 1, 1, &dw);
    if (!err) err = GpuCreateWorld(ctx, 1, 1, &pw);
    if (!err) err = GpuCreateWorld(ctx, 16, 1, &gw);  // the current frame's signature codes (read only when check)
    if (!err) {
        mrd::MrdStabValues sv[5 * mrd::kTimeMaxFrames];
        GpuDispatch d[6 * mrd::kTimeMaxFrames + 3];
        int nd = 0;
        mrd::MrdStabSigValues gv;
        gv.curPitch = (int)(ctx.src->rowbytes / kBpp);
        gv.in16f = 0;
        gv.curW = ctx.src->width;
        gv.curH = ctx.src->height;
        gv.lw = a.lw;
        gv.lh = a.lh;
        gv.cx0 = cx0;
        gv.cy0 = cy0;
        if (check) d[nd++] = {"MrdStabSig", 16u, 1u, {ctx.src, gw, nullptr, nullptr}, 2, &gv, sizeof(gv)};
        for (int k = 0; k < a.n; ++k) {
            const PF_EffectWorld* fw = (ctx.frames && ctx.frames->world[k]) ? ctx.frames->world[k] : nullptr;
            const bool valid = fw != nullptr && a.w[k] != 0.f;
            if (!fw) fw = ctx.src;  // placeholder (not read)
            mrd::MrdStabValues& s = sv[k];
            s.curPitch = (int)(ctx.src->rowbytes / kBpp);
            s.frmPitch = (int)(fw->rowbytes / kBpp);
            s.sadPitch = (int)(sad->rowbytes / kBpp);
            s.dPitch = (int)(dw->rowbytes / kBpp);
            s.in16f = 0;
            s.curW = ctx.src->width;
            s.curH = ctx.src->height;
            s.frmW = fw->width;
            s.frmH = fw->height;
            s.r = r;
            s.gx = a.gx;
            s.gy = a.gy;
            s.lw = a.lw;
            s.lh = a.lh;
            s.cx0 = cx0;
            s.cy0 = cy0;
            s.fx0 = (int)a.layer_x0 - a.f_origin_x[k];
            s.fy0 = (int)a.layer_y0 - a.f_origin_y[k];
            s.subpixel = a.subpixel;
            s.k = k;
            s.valid = valid ? 1 : 0;
            s.regions = regions;
            s.q = -1;
            s.i0 = 0;
            s.i1 = a.gx;
            s.j0 = 0;
            s.j1 = a.gy;
            s.preset = preset ? 1 : 0;
            s.sigCheck = check ? 1 : 0;
            s.sigLo = sig_lo;
            s.sigHi = sig_hi;
            s.wt = valid ? a.w[k] : 0.f;
            if (valid)
                d[nd++] = {"MrdStabSad", (unsigned)ns, (unsigned)ns, {ctx.src, fw, gw, sad}, 4, &s, sizeof(s)};
            d[nd++] = {"MrdStabPick", 1u, 1u, {ctx.src, fw, sad, dw}, 4, &s, sizeof(s)};
            for (int q = 0; regions == 4 && q < 4; ++q) {
                mrd::MrdStabValues& t = sv[a.n + 4 * k + q];
                t = s;
                t.q = q;
                t.k = a.n + 4 * k + q;
                mrd::StabQuarter(a, q, &t.i0, &t.i1, &t.j0, &t.j1);
                d[nd++] = {"MrdStabPick", 1u, 1u, {ctx.src, fw, sad, dw}, 4, &t, sizeof(t)};
            }
        }
        mrd::MrdStabFitValues fv;
        fv.in16f = 0;
        fv.n = a.n;
        fv.regions = regions;
        fv.gx = a.gx;
        fv.gy = a.gy;
        fv.lw = a.lw;
        fv.lh = a.lh;
        fv.r = r;
        fv.preset = preset ? 1 : 0;
        fv.sigCheck = check ? 1 : 0;
        fv.sigLo = sig_lo;
        fv.sigHi = sig_hi;
        fv.curWt = a.cur_w;
        fv.amount = a.amount;
        fv.maxCorr = a.max_corr;
        fv.pmx = preset ? a.pre_mx : 0.f;
        fv.pmy = preset ? a.pre_my : 0.f;
        fv.pa = preset ? a.pre_a : 0.f;
        fv.pb = preset ? a.pre_b : 0.f;
        d[nd++] = {"MrdStabFit", 1u, 1u, {dw, gw, pw, nullptr}, 3, &fv, sizeof(fv)};
        mrd::MrdStabApplyValues v;
        v.curPitch = (int)(ctx.src->rowbytes / kBpp);
        v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
        v.in16f = 0;
        v.curW = ctx.src->width;
        v.curH = ctx.src->height;
        v.dstW = ctx.dst->width;
        v.dstH = ctx.dst->height;
        v.edge = a.edge;
        v.lw = a.lw;
        v.lh = a.lh;
        v.cx0 = cx0;
        v.cy0 = cy0;
        v.zoom = a.zoom;
        v.layerX0 = a.layer_x0;
        v.layerY0 = a.layer_y0;
        d[nd++] = {"MrdStabApply", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, pw, ctx.dst, nullptr},
                   3, &v, sizeof(v)};
        err = GpuRun(ctx, d, nd);
    }
    PF_Err e2 = PF_Err_NONE;
    if (gw) e2 = GpuDisposeWorld(ctx, gw);
    if (pw) {
        const PF_Err e3 = GpuDisposeWorld(ctx, pw);
        if (!e2) e2 = e3;
    }
    if (dw) {
        const PF_Err e3 = GpuDisposeWorld(ctx, dw);
        if (!e2) e2 = e3;
    }
    if (sad) {
        const PF_Err e3 = GpuDisposeWorld(ctx, sad);
        if (!e2) e2 = e3;
    }
    return err ? err : e2;
}

}  // namespace aegl
