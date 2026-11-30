// Effect-side helpers for the glow family (mrd/glowfx.h): CPU run and the GPU
// pass chain — extract into E (dst + a (rx, ry) apron), then per scale an H
// blur (MrdChanBlurH, E -> T) and a V blur accumulated into ACC
// (MrdGlowBlurV) — or, for wide scales, the pyramid chain (MrdGlowDown, H, V,
// MrdGlowUp) — then the composite (src + ACC -> dst). Depth slices (Z glow)
// first write each scale's slice of E into Es (MrdGlowZSlice; the depth is
// ctx.src2, else the source). Edge flash extracts the Back (ctx.src2) into E1
// (MrdGlowFlashBack), accumulates scale 1 in acc2, mixes the two by the
// Front's alpha (MrdGlowFlashMix) and composites over Front-over-Back
// (MrdGlowFlashBase -> S). Glows grow past the layer: pad = (rx + 1, ry + 1)
// (the +1 covers the 3x3 edge extract).
#pragma once

#include <vector>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/glowfx.h"
#include "mrd_kernel_values.h"

namespace aegl {

inline void FillGlowPlacement(mrd::GlowFxArgs& a, const Recipe& rec) {
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
}

inline void GlowPad(const mrd::GlowFxArgs& a, int* pad_x, int* pad_y) {
    *pad_x = a.rx + 1;
    *pad_y = a.ry + 1;
}

inline PF_Err RunGlowFxCpu(const CpuCtx& ctx, mrd::GlowFxArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    a.has_depth = ctx.src2 ? 1 : 0;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::GlowFxRender(SrcView<mrd::Px8>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px8>(ctx.src2) : mrd::ConstView<mrd::Px8>{},
                              DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::GlowFxRender(SrcView<mrd::Px16>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px16>(ctx.src2) : mrd::ConstView<mrd::Px16>{},
                              DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::GlowFxRender(SrcView<mrd::PxF>(ctx.src),
                              ctx.src2 ? SrcView<mrd::PxF>(ctx.src2) : mrd::ConstView<mrd::PxF>{},
                              DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunGlowFxGpu(const GpuCtx& ctx, const mrd::GlowFxArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int dw = ctx.dst->width, dh = ctx.dst->height;
    const int ew = dw + 2 * a.rx, eh = dh + 2 * a.ry;
    const bool zs = a.zlayers >= 2;
    const bool fl = a.flash != 0;
    PF_EffectWorld *E0 = nullptr, *Es = nullptr, *T = nullptr, *acc = nullptr;
    PF_EffectWorld *E1 = nullptr, *acc2 = nullptr, *S = nullptr;  // edge flash
    std::vector<PF_EffectWorld*> scratch;  // pyramid levels (disposed with E/T/acc)
    PF_Err err = GpuCreateWorld(ctx, ew, eh, &E0);
    if (!err && zs) err = GpuCreateWorld(ctx, ew, eh, &Es);
    if (!err) err = GpuCreateWorld(ctx, dw, eh, &T);
    if (!err) err = GpuCreateWorld(ctx, dw, dh, &acc);
    if (!err && fl) err = GpuCreateWorld(ctx, ew, eh, &E1);
    if (!err && fl) err = GpuCreateWorld(ctx, dw, dh, &acc2);
    if (!err && fl) err = GpuCreateWorld(ctx, dw, dh, &S);
    if (!err) {
        mrd::MrdGlowXValues x;
        x.srcPitch = (int)(ctx.src->rowbytes / kBpp);
        x.dstPitch = (int)(E0->rowbytes / kBpp);
        x.in16f = 0;
        x.srcW = ctx.src->width;
        x.srcH = ctx.src->height;
        x.dstW = ew;
        x.dstH = eh;
        x.offX = ctx.origin_x;
        x.offY = ctx.origin_y;
        x.rx = a.rx;
        x.ry = a.ry;
        x.extract = a.extract;
        x.e0 = a.e[0]; x.e1 = a.e[1]; x.e2 = a.e[2]; x.e3 = a.e[3]; x.e4 = a.e[4];
        x.e5 = a.e[5]; x.e6 = a.e[6];

        mrd::MrdChanBlurValues h[4];
        mrd::MrdGlowVValues v[4];
        mrd::MrdGlowPyrValues pd[4], pu[4];
        mrd::MrdGlowZValues zv[4];
        mrd::MrdGlowFlValues fv;
        GpuDispatch d[5 + 5 * 4];
        int n = 0;
        d[n++] = {"MrdGlowExtract", (unsigned)ew, (unsigned)eh, {ctx.src, E0, nullptr, nullptr}, 2,
                  &x, sizeof(x)};
        const PF_EffectWorld* zw = ctx.src2 ? ctx.src2 : ctx.src;  // depth: the layer, else the source
        if (fl) {
            // Edge flash: the Back's extract x (1 - Front alpha) -> E1; later the
            // mix (acc, acc2 -> acc) and the Front-over-Back base S.
            fv.srcPitch = (int)(ctx.src->rowbytes / kBpp);
            fv.backPitch = (int)(zw->rowbytes / kBpp);
            fv.accPitch = (int)(acc->rowbytes / kBpp);
            fv.ePitch = (int)(E1->rowbytes / kBpp);
            fv.sPitch = (int)(S->rowbytes / kBpp);
            fv.in16f = 0;
            fv.srcW = ctx.src->width;
            fv.srcH = ctx.src->height;
            fv.backW = zw->width;
            fv.backH = zw->height;
            fv.ew = ew;
            fv.eh = eh;
            fv.dstW = dw;
            fv.dstH = dh;
            fv.offX = ctx.origin_x;
            fv.offY = ctx.origin_y;
            fv.offBX = ctx.origin2_x;
            fv.offBY = ctx.origin2_y;
            fv.rx = a.rx;
            fv.ry = a.ry;
            fv.hasBack = ctx.src2 ? 1 : 0;
            fv.extract = a.extract;
            fv.e0 = a.e[0]; fv.e1 = a.e[1]; fv.e2 = a.e[2]; fv.e3 = a.e[3]; fv.e4 = a.e[4];
            fv.e5 = a.e[5]; fv.e6 = a.e[6];
            d[n++] = {"MrdGlowFlashBack", (unsigned)ew, (unsigned)eh, {zw, ctx.src, E1, nullptr}, 3, &fv, sizeof(fv)};
        }
        for (int s = 0; s < a.nscales && s < 4 && !err; ++s) {
            // What this scale blurs (its depth slice / the Back's extract) and where it accumulates.
            PF_EffectWorld* E = zs ? Es : (fl && s == 1 ? E1 : E0);
            PF_EffectWorld* A = fl && s == 1 ? acc2 : acc;
            const int first = (s == 0 || (fl && s == 1)) ? 1 : 0;
            if (zs) {
                mrd::MrdGlowZValues& z = zv[s];
                z.ePitch = (int)(E0->rowbytes / kBpp);
                z.zPitch = (int)(zw->rowbytes / kBpp);
                z.dstPitch = (int)(Es->rowbytes / kBpp);
                z.in16f = 0;
                z.zW = zw->width;
                z.zH = zw->height;
                z.dstW = ew;
                z.dstH = eh;
                z.offX = (ctx.src2 ? ctx.origin2_x : ctx.origin_x) - a.rx;
                z.offY = (ctx.src2 ? ctx.origin2_y : ctx.origin_y) - a.ry;
                z.invert = a.depth_invert;
                z.layers = a.zlayers;
                z.slice = s;
                z.znear = a.znear;
                z.zfar = a.zfar;
                d[n++] = {"MrdGlowZSlice", (unsigned)ew, (unsigned)eh, {E0, zw, Es, nullptr}, 3, &z, sizeof(z)};
            }
            if (a.pf[s] > 1) {
                // Pyramid path (mrd::GlowSetScale): E -> EL -> TL -> BL -> acc.
                const int f = a.pf[s];
                const int ex0 = (int)a.layer_x0 - a.rx, ey0 = (int)a.layer_y0 - a.ry;
                const int bx0 = mrd::GlowFloorDiv(ex0, f), by0 = mrd::GlowFloorDiv(ey0, f);
                const int bw = mrd::GlowFloorDiv(ex0 + ew - 1, f) - bx0 + 1;
                const int bh = mrd::GlowFloorDiv(ey0 + eh - 1, f) - by0 + 1;
                const int ryl = a.rys[s];
                PF_EffectWorld *EL = nullptr, *TL = nullptr, *BL = nullptr;
                err = GpuCreateWorld(ctx, bw, bh, &EL);
                if (EL) scratch.push_back(EL);
                if (!err) err = GpuCreateWorld(ctx, bw, bh + 2 * ryl, &TL);
                if (TL) scratch.push_back(TL);
                if (!err) err = GpuCreateWorld(ctx, bw, bh, &BL);
                if (BL) scratch.push_back(BL);
                if (err) break;
                mrd::MrdGlowPyrValues& ds = pd[s];
                ds.srcPitch = (int)(E->rowbytes / kBpp);
                ds.auxPitch = ds.srcPitch;
                ds.dstPitch = (int)(EL->rowbytes / kBpp);
                ds.in16f = 0;
                ds.srcW = ew;
                ds.srcH = eh;
                ds.dstW = bw;
                ds.dstH = bh;
                ds.f = f;
                ds.bx0 = bx0;
                ds.by0 = by0;
                ds.ex0 = ex0;
                ds.ey0 = ey0;
                ds.layerX0 = a.layer_x0;
                ds.layerY0 = a.layer_y0;
                ds.g = a.g[s];
                ds.first = first;
                mrd::MrdChanBlurValues& hs = h[s];
                hs.srcPitch = (int)(EL->rowbytes / kBpp);
                hs.auxPitch = hs.srcPitch;
                hs.dstPitch = (int)(TL->rowbytes / kBpp);
                hs.in16f = 0;
                hs.srcW = bw;
                hs.srcH = bh;
                hs.auxW = bw;
                hs.auxH = bh;
                hs.dstW = bw;
                hs.dstH = bh + 2 * ryl;
                hs.offX = 0;
                hs.offY = -ryl;
                hs.auxOffX = 0;
                hs.auxOffY = 0;
                hs.radius = a.rxs[s];
                hs.filter = a.filter;
                hs.edge = 1;  // transparent past the block grid
                hs.pre = 0;
                hs.post = 0;
                hs.combine = 0;
                hs.w0 = a.wx[s][0]; hs.w1 = a.wx[s][1]; hs.w2 = a.wx[s][2]; hs.w3 = a.wx[s][3];
                hs.q0 = hs.q1 = hs.q2 = hs.q3 = hs.q4 = 0.f;
                mrd::MrdGlowVValues& vs = v[s];
                vs.tPitch = (int)(TL->rowbytes / kBpp);
                vs.accPitch = (int)(BL->rowbytes / kBpp);
                vs.dstPitch = vs.accPitch;
                vs.in16f = 0;
                vs.dstW = bw;
                vs.dstH = bh;
                vs.ry = ryl;
                vs.radius = ryl;
                vs.filter = a.filter;
                vs.w0 = a.wy[s][0]; vs.w1 = a.wy[s][1]; vs.w2 = a.wy[s][2]; vs.w3 = a.wy[s][3];
                vs.g = 1.f;
                vs.first = 1;
                mrd::MrdGlowPyrValues& us = pu[s];
                us = ds;
                us.srcPitch = (int)(BL->rowbytes / kBpp);
                us.auxPitch = (int)(A->rowbytes / kBpp);
                us.dstPitch = us.auxPitch;
                us.srcW = bw;
                us.srcH = bh;
                us.dstW = dw;
                us.dstH = dh;
                d[n++] = {"MrdGlowDown", (unsigned)bw, (unsigned)bh, {E, EL, nullptr, nullptr}, 2,
                          &ds, sizeof(ds)};
                d[n++] = {"MrdChanBlurH", (unsigned)bw, (unsigned)(bh + 2 * ryl),
                          {EL, TL, nullptr, nullptr}, 2, &hs, sizeof(hs)};
                d[n++] = {"MrdGlowBlurV", (unsigned)bw, (unsigned)bh, {TL, BL, BL, nullptr}, 3, &vs,
                          sizeof(vs)};
                d[n++] = {"MrdGlowUp", (unsigned)dw, (unsigned)dh, {BL, A, A, nullptr}, 3, &us,
                          sizeof(us)};
                continue;
            }
            mrd::MrdChanBlurValues& hs = h[s];
            hs.srcPitch = (int)(E->rowbytes / kBpp);
            hs.auxPitch = hs.srcPitch;
            hs.dstPitch = (int)(T->rowbytes / kBpp);
            hs.in16f = 0;
            hs.srcW = ew;
            hs.srcH = eh;
            hs.auxW = ew;
            hs.auxH = eh;
            hs.dstW = dw;
            hs.dstH = eh;
            hs.offX = a.rx;
            hs.offY = 0;
            hs.auxOffX = 0;
            hs.auxOffY = 0;
            hs.radius = a.rxs[s];
            hs.filter = a.filter;
            hs.edge = 4;  // hold: E covers every tap
            hs.pre = 0;
            hs.post = 0;
            hs.combine = 0;
            hs.w0 = a.wx[s][0]; hs.w1 = a.wx[s][1]; hs.w2 = a.wx[s][2]; hs.w3 = a.wx[s][3];
            hs.q0 = hs.q1 = hs.q2 = hs.q3 = hs.q4 = 0.f;
            mrd::MrdGlowVValues& vs = v[s];
            vs.tPitch = (int)(T->rowbytes / kBpp);
            vs.accPitch = (int)(A->rowbytes / kBpp);
            vs.dstPitch = vs.accPitch;
            vs.in16f = 0;
            vs.dstW = dw;
            vs.dstH = dh;
            vs.ry = a.ry;
            vs.radius = a.rys[s];
            vs.filter = a.filter;
            vs.w0 = a.wy[s][0]; vs.w1 = a.wy[s][1]; vs.w2 = a.wy[s][2]; vs.w3 = a.wy[s][3];
            vs.g = a.g[s];
            vs.first = first;
            d[n++] = {"MrdChanBlurH", (unsigned)dw, (unsigned)eh, {E, T, nullptr, nullptr}, 2, &hs,
                      sizeof(hs)};
            d[n++] = {"MrdGlowBlurV", (unsigned)dw, (unsigned)dh, {T, A, A, nullptr}, 3, &vs,
                      sizeof(vs)};
        }
        if (fl && !err) {
            d[n++] = {"MrdGlowFlashMix", (unsigned)dw, (unsigned)dh, {ctx.src, acc, acc2, acc}, 4, &fv, sizeof(fv)};
            d[n++] = {"MrdGlowFlashBase", (unsigned)dw, (unsigned)dh, {ctx.src, zw, S, nullptr}, 3, &fv, sizeof(fv)};
        }
        const PF_EffectWorld* cs = fl ? S : ctx.src;  // the composite's source (flash: Front over Back)
        mrd::MrdGlowCValues c;
        c.srcPitch = (int)(cs->rowbytes / kBpp);
        c.accPitch = (int)(acc->rowbytes / kBpp);
        c.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
        c.in16f = 0;
        c.srcW = cs->width;
        c.srcH = cs->height;
        c.dstW = dw;
        c.dstH = dh;
        c.offX = fl ? 0 : ctx.origin_x;
        c.offY = fl ? 0 : ctx.origin_y;
        c.composite = a.composite;
        c.c0 = a.c[0]; c.c1 = a.c[1]; c.c2 = a.c[2]; c.c3 = a.c[3]; c.c4 = a.c[4];
        c.c5 = a.c[5]; c.c6 = a.c[6]; c.c7 = a.c[7]; c.c8 = a.c[8]; c.c9 = a.c[9];
        c.c11 = a.c[11];
        c.layerX0 = a.layer_x0;
        c.layerY0 = a.layer_y0;
        c.invDsx = a.inv_dsx;
        c.invDsy = a.inv_dsy;
        c.salt = (int)a.salt;
        if (!err) {
            d[n++] = {"MrdGlowComposite", (unsigned)dw, (unsigned)dh,
                      {cs, acc, ctx.dst, nullptr}, 3, &c, sizeof(c)};
            err = GpuRun(ctx, d, n);
        }
    }
    PF_Err e2 = PF_Err_NONE;
    scratch.push_back(acc);
    scratch.push_back(T);
    scratch.push_back(Es);
    scratch.push_back(E0);
    scratch.push_back(E1);
    scratch.push_back(acc2);
    scratch.push_back(S);
    for (PF_EffectWorld* w : scratch) {
        if (!w) continue;
        const PF_Err de = GpuDisposeWorld(ctx, w);
        if (!e2) e2 = de;
    }
    return err ? err : e2;
}

}  // namespace aegl
