// Effect-side helpers for spatial infill (mrd/infill.h): the hole matte is the
// first layer param (ctx.src2). CPU run, and the GPU push-pull: MrdInfillInit
// (level 0 C, W over the whole layer), MrdInfillDown per level, MrdInfillTop,
// MrdInfillUp per level, MrdInfillFinal (level 0's pull straight into dst).
// Hosts pad globally (the pyramid covers the whole layer, whatever the ROI).
#pragma once

#include <vector>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/infill.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline PF_Err RunInfillCpu(const CpuCtx& ctx, mrd::InfillArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::InfillRender(SrcView<mrd::Px8>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px8>(ctx.src2) : mrd::ConstView<mrd::Px8>{},
                              DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::InfillRender(SrcView<mrd::Px16>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px16>(ctx.src2) : mrd::ConstView<mrd::Px16>{},
                              DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::InfillRender(SrcView<mrd::PxF>(ctx.src),
                              ctx.src2 ? SrcView<mrd::PxF>(ctx.src2) : mrd::ConstView<mrd::PxF>{},
                              DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunInfillGpu(const GpuCtx& ctx, const mrd::InfillArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    int lw[mrd::kInfillMaxLevels], lh[mrd::kInfillMaxLevels];
    const int n = mrd::InfillLevels(a.lw, a.lh, lw, lh);
    const int T = n - 1;
    PF_EffectWorld* C[mrd::kInfillMaxLevels] = {};
    PF_EffectWorld* W[mrd::kInfillMaxLevels] = {};
    PF_EffectWorld* F[mrd::kInfillMaxLevels] = {};
    PF_Err err = PF_Err_NONE;
    for (int L = 0; L < n && !err; ++L) {
        err = GpuCreateWorld(ctx, lw[L], lh[L], &C[L]);
        if (!err) err = GpuCreateWorld(ctx, lw[L], lh[L], &W[L]);
        if (!err && L >= 1) err = GpuCreateWorld(ctx, lw[L], lh[L], &F[L]);
    }
    if (!err) {
        const PF_EffectWorld* matte = ctx.src2 ? ctx.src2 : ctx.src;  // placeholder when absent (hasMatte 0)
        mrd::MrdInfillValues base;
        base.aPitch = base.bPitch = base.cPitch = base.dPitch = 0;
        base.in16f = 0;
        base.aW = ctx.src->width;
        base.aH = ctx.src->height;
        base.bW = matte->width;
        base.bH = matte->height;
        base.w0 = base.h0 = base.w1 = base.h1 = 1;
        base.dstW = ctx.dst->width;
        base.dstH = ctx.dst->height;
        base.sx0 = (int)a.layer_x0 - ctx.origin_x;
        base.sy0 = (int)a.layer_y0 - ctx.origin_y;
        base.mx0 = (int)a.layer_x0 - ctx.origin2_x;
        base.my0 = (int)a.layer_y0 - ctx.origin2_y;
        base.hasMatte = ctx.src2 ? 1 : 0;
        base.fillAlpha = a.fill_alpha;
        base.useAlpha = a.use_alpha;
        base.invert = a.invert;
        base.expand = a.expand;
        base.show = a.show;
        base.thr = a.thr;
        base.soft = a.soft;
        base.layerX0 = a.layer_x0;
        base.layerY0 = a.layer_y0;
        auto pitch = [](const PF_EffectWorld* w) { return (int)(w->rowbytes / kBpp); };
        std::vector<mrd::MrdInfillValues> v((size_t)(2 * n + 2), base);
        std::vector<GpuDispatch> d((size_t)(2 * n + 2));
        int nd = 0;
        // Level 0.
        v[nd].aPitch = pitch(ctx.src);
        v[nd].bPitch = pitch(matte);
        v[nd].cPitch = pitch(C[0]);
        v[nd].dPitch = pitch(W[0]);
        v[nd].w0 = lw[0];
        v[nd].h0 = lh[0];
        d[nd] = {"MrdInfillInit", (unsigned)lw[0], (unsigned)lh[0], {ctx.src, matte, C[0], W[0]}, 4, &v[nd],
                 sizeof(v[nd])};
        ++nd;
        // Push.
        for (int L = 1; L < n; ++L) {
            v[nd].aPitch = pitch(C[L - 1]);
            v[nd].bPitch = pitch(W[L - 1]);
            v[nd].cPitch = pitch(C[L]);
            v[nd].dPitch = pitch(W[L]);
            v[nd].w0 = lw[L];
            v[nd].h0 = lh[L];
            v[nd].w1 = lw[L - 1];
            v[nd].h1 = lh[L - 1];
            d[nd] = {"MrdInfillDown", (unsigned)lw[L], (unsigned)lh[L], {C[L - 1], W[L - 1], C[L], W[L]}, 4, &v[nd],
                     sizeof(v[nd])};
            ++nd;
        }
        // Pull.
        v[nd].aPitch = pitch(C[T]);
        v[nd].bPitch = pitch(W[T]);
        v[nd].cPitch = pitch(F[T]);
        v[nd].w0 = lw[T];
        v[nd].h0 = lh[T];
        d[nd] = {"MrdInfillTop", (unsigned)lw[T], (unsigned)lh[T], {C[T], W[T], F[T], nullptr}, 3, &v[nd],
                 sizeof(v[nd])};
        ++nd;
        for (int L = T - 1; L >= 1; --L) {
            v[nd].aPitch = pitch(C[L]);
            v[nd].bPitch = pitch(W[L]);
            v[nd].cPitch = pitch(F[L + 1]);
            v[nd].dPitch = pitch(F[L]);
            v[nd].w0 = lw[L];
            v[nd].h0 = lh[L];
            v[nd].w1 = lw[L + 1];
            v[nd].h1 = lh[L + 1];
            d[nd] = {"MrdInfillUp", (unsigned)lw[L], (unsigned)lh[L], {C[L], W[L], F[L + 1], F[L]}, 4, &v[nd],
                     sizeof(v[nd])};
            ++nd;
        }
        v[nd].aPitch = pitch(C[0]);
        v[nd].bPitch = pitch(W[0]);
        v[nd].cPitch = pitch(F[1]);
        v[nd].dPitch = pitch(ctx.dst);
        v[nd].w0 = lw[0];
        v[nd].h0 = lh[0];
        v[nd].w1 = lw[1];
        v[nd].h1 = lh[1];
        d[nd] = {"MrdInfillFinal", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {C[0], W[0], F[1], ctx.dst},
                 4, &v[nd], sizeof(v[nd])};
        ++nd;
        err = GpuRun(ctx, d.data(), nd);
    }
    PF_Err e2 = PF_Err_NONE;
    for (int L = 0; L < mrd::kInfillMaxLevels; ++L)
        for (PF_EffectWorld* w : {C[L], W[L], F[L]}) {
            if (!w) continue;
            const PF_Err de = GpuDisposeWorld(ctx, w);
            if (!e2) e2 = de;
        }
    return err ? err : e2;
}

}  // namespace aegl
