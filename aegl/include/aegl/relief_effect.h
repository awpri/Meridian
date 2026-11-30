// Effect-side helpers for the relief & screen engine (mrd/relief.h): the Bumps
// layer is the optional second input (ctx.src2; the source stands in when it
// is disconnected). CPU run, and the GPU chain — MrdReliefH (bumps -> inter,
// the plane's columns plus an r-row apron), MrdReliefV (inter -> the smoothed
// premultiplied plane, dst + bd px border), MrdReliefComposite (plane + src ->
// dst). Pad covers the plane border + blur (bd + r) and the lens offset; the
// output never grows past the source layer (clip hook).
#pragma once

#include <cmath>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/relief.h"
#include "mrd_kernel_values.h"

namespace aegl {

// Screen modes read the plane up to ~0.71 cell from the pixel.
inline int ReliefBorder(int mode, float cell) {
    if (mode == mrd::kReliefEdges) return 2;  // double edges read the slope at +-1
    return mode == mrd::kReliefHalftone || mode == mrd::kReliefHalftoneColor ? (int)std::ceil(cell * 0.7072f) + 2 : 1;
}

inline void ReliefPad(const mrd::ReliefArgs& a, int* pad_x, int* pad_y) {
    int p = (a.bd < 1 ? 1 : a.bd) + a.r;
    if (a.mode == mrd::kReliefDistort || a.mode == mrd::kReliefGlass || a.mode == mrd::kReliefChroma ||
        a.mode == mrd::kReliefLensBlur) {
        float k = std::fabs(a.kr) > std::fabs(a.kg) ? std::fabs(a.kr) : std::fabs(a.kg);
        k = k > std::fabs(a.kb) ? k : std::fabs(a.kb);
        if (a.mode == mrd::kReliefDistort || a.mode == mrd::kReliefLensBlur) k = 1.f;
        const int d = (int)std::ceil(std::fabs(a.disp) * k) + 2;
        p = p > d ? p : d;
    }
    *pad_x = p;
    *pad_y = p;
}

inline bool ReliefClip(const Recipe&) { return true; }

inline PF_Err RunReliefCpu(const CpuCtx& ctx, mrd::ReliefArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    a.has_bumps = ctx.src2 ? 1 : 0;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::ReliefRender(SrcView<mrd::Px8>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px8>(ctx.src2) : mrd::ConstView<mrd::Px8>{},
                              DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::ReliefRender(SrcView<mrd::Px16>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px16>(ctx.src2) : mrd::ConstView<mrd::Px16>{},
                              DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::ReliefRender(SrcView<mrd::PxF>(ctx.src),
                              ctx.src2 ? SrcView<mrd::PxF>(ctx.src2) : mrd::ConstView<mrd::PxF>{},
                              DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

// The GPU chain with an explicit relief map: `bumps` (a BGRA128 world) whose pixel (box, boy) sits under dst(0, 0).
// MRD Z Defocus's estimated depth plane comes in this way.
inline PF_Err RunReliefGpuWith(const GpuCtx& ctx, const mrd::ReliefArgs& a, const PF_EffectWorld* bumps, int box,
                               int boy) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int dw = ctx.dst->width, dh = ctx.dst->height;
    const int bd = a.bd < 1 ? 1 : a.bd;
    const int hw = dw + 2 * bd, hh = dh + 2 * bd, ih = hh + 2 * a.r;
    PF_EffectWorld *inter = nullptr, *plane = nullptr;
    PF_Err err = GpuCreateWorld(ctx, hw, ih, &inter);
    if (!err) err = GpuCreateWorld(ctx, hw, hh, &plane);
    if (!err) {
        mrd::MrdReliefHValues h;
        h.srcPitch = (int)(bumps->rowbytes / kBpp);
        h.dstPitch = (int)(inter->rowbytes / kBpp);
        h.in16f = 0;
        h.srcW = bumps->width;
        h.srcH = bumps->height;
        h.dstW = hw;
        h.dstH = ih;
        h.offX = box - bd;
        h.offY = boy - bd - a.r;
        h.lensNoise = a.lens_noise;
        h.lx0 = a.layer_x0 - (float)box;
        h.ly0 = a.layer_y0 - (float)boy;
        h.invDsx = a.inv_dsx;
        h.invDsy = a.inv_dsy;
        h.noiseCell = a.noise_cell;
        h.noiseSalt = (int)a.noise_salt;
        h.noiseOct = a.noise_oct;
        h.noiseEvo = a.noise_evo;
        h.planeHold = a.plane_hold;
        h.radius = a.r;
        h.width = a.wx;
        h.range = a.range;

        mrd::MrdReliefVValues v;
        v.srcPitch = (int)(inter->rowbytes / kBpp);
        v.dstPitch = (int)(plane->rowbytes / kBpp);
        v.in16f = 0;
        v.dstW = hw;
        v.dstH = hh;
        v.radius = a.r;
        v.width = a.wy;
        v.range = a.range;

        mrd::MrdReliefCValues c;
        c.hPitch = (int)(plane->rowbytes / kBpp);
        c.hW = hw;
        c.hH = hh;
        c.bd = bd;
        c.srcPitch = (int)(ctx.src->rowbytes / kBpp);
        c.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
        c.in16f = 0;
        c.srcW = ctx.src->width;
        c.srcH = ctx.src->height;
        c.dstW = dw;
        c.dstH = dh;
        c.offX = ctx.origin_x;
        c.offY = ctx.origin_y;
        c.mode = a.mode;
        c.gray = a.gray;
        c.gx = a.gx;
        c.gy = a.gy;
        c.lx = a.lx;
        c.ly = a.ly;
        c.lz = a.lz;
        c.hx = a.hx;
        c.hy = a.hy;
        c.hz = a.hz;
        c.ambient = a.ambient;
        c.ks = a.ks;
        c.shin = a.shin;
        c.specFlat = a.spec_flat;
        c.sr = a.sr;
        c.sg = a.sg;
        c.sb = a.sb;
        c.disp = a.disp;
        c.kr = a.kr;
        c.kg = a.kg;
        c.kb = a.kb;
        c.samples = a.samples;
        c.layerX0 = a.layer_x0;
        c.layerY0 = a.layer_y0;
        c.cell = a.cell;
        c.cs0 = a.cs[0];
        c.cs1 = a.cs[1];
        c.cs2 = a.cs[2];
        c.cs3 = a.cs[3];
        c.sn0 = a.sn[0];
        c.sn1 = a.sn[1];
        c.sn2 = a.sn[2];
        c.sn3 = a.sn[3];
        c.screens = a.screens;
        c.ir = a.ink[0];
        c.ig = a.ink[1];
        c.ib = a.ink[2];
        c.pr = a.paper[0];
        c.pg = a.paper[1];
        c.pb = a.paper[2];
        c.ringX = a.ring_x;
        c.ringY = a.ring_y;
        c.lo0 = a.lo[0];
        c.lo1 = a.lo[1];
        c.lo2 = a.lo[2];
        c.lo3 = a.lo[3];
        c.hi0 = a.hi[0];
        c.hi1 = a.hi[1];
        c.hi2 = a.hi[2];
        c.hi3 = a.hi[3];
        c.lw = a.lw;
        c.strokeLen = a.stroke_len;
        c.jitter = a.jitter;
        c.salt = (int)a.salt;
        c.edgeGain = a.edge_gain;
        c.edgeThr = a.edge_thr;
        c.edgeSoft = a.edge_soft;
        c.levels = a.levels;
        c.posterSoft = a.poster_soft;
        c.edgeKind = a.edge_kind;
        c.edgePow = a.edge_pow;
        c.hue = a.hue;
        c.edgeAdd = a.edge_add;
        c.matteLuma = a.matte_luma;
        c.matteInvert = a.matte_invert;
        c.matteMultiply = a.matte_multiply;
        c.showMatte = a.show_matte;
        c.fogKind = a.fog_kind;
        c.depthInvert = a.depth_invert;
        c.fogNear = a.fog_near;
        c.fogFar = a.fog_far;
        c.fogDensity = a.fog_density;
        c.fogAmount = a.fog_amount;
        c.zkind = a.zkind;
        c.zblades = a.zblades;
        c.zshow = a.zshow;
        c.zfocus = a.zfocus;
        c.zdof = a.zdof;
        c.zrange = a.zrange;
        c.zmax = a.zmax;
        c.zrot = a.zrot;
        c.zgamma = a.zgamma;
        c.amtL = a.amt_l;
        c.amtC = a.amt_c;
        c.skinCb = a.skin_cb;
        c.skinCr = a.skin_cr;
        c.skinRange = a.skin_range;
        c.bright = a.bright;
        c.warmth = a.warmth;
        c.nlights = a.nlights;
        c.l0x = a.lp[0][0];
        c.l0y = a.lp[0][1];
        c.l0z = a.lp[0][2];
        c.l1x = a.lp[1][0];
        c.l1y = a.lp[1][1];
        c.l1z = a.lp[1][2];
        c.c0r = a.lc[0][0];
        c.c0g = a.lc[0][1];
        c.c0b = a.lc[0][2];
        c.c1r = a.lc[1][0];
        c.c1g = a.lc[1][1];
        c.c1b = a.lc[1][2];
        c.lfall = a.lfall;

        GpuDispatch d[3];
        d[0] = {"MrdReliefH", (unsigned)hw, (unsigned)ih, {bumps, inter, nullptr, nullptr}, 2, &h,
                sizeof(h)};
        d[1] = {"MrdReliefV", (unsigned)hw, (unsigned)hh, {inter, plane, nullptr, nullptr}, 2, &v,
                sizeof(v)};
        d[2] = {"MrdReliefComposite", (unsigned)dw, (unsigned)dh, {plane, ctx.src, ctx.dst, nullptr},
                3, &c, sizeof(c)};
        err = GpuRun(ctx, d, 3);
    }
    PF_Err e2 = PF_Err_NONE;
    PF_EffectWorld* const made[2] = {plane, inter};
    for (PF_EffectWorld* w : made) {
        if (!w) continue;
        const PF_Err de = GpuDisposeWorld(ctx, w);
        if (!e2) e2 = de;
    }
    return err ? err : e2;
}

// The Bumps layer (the second input) is the relief map; the source stands in when it is disconnected.
inline PF_Err RunReliefGpu(const GpuCtx& ctx, const mrd::ReliefArgs& a) {
    const PF_EffectWorld* bumps = ctx.src2 ? ctx.src2 : ctx.src;
    const int box = ctx.src2 ? ctx.origin2_x : ctx.origin_x;
    const int boy = ctx.src2 ? ctx.origin2_y : ctx.origin_y;
    return RunReliefGpuWith(ctx, a, bumps, box, boy);
}

}  // namespace aegl
