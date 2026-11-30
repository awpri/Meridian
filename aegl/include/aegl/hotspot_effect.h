// Effect-side helpers for light-tracking gathers (mrd/hotspot.h): the hotspot
// finder moves a gather op's light position (p[0], p[1]) onto the layer's
// brightest spot + an offset and fades its brightness (p[4]) below a minimum.
// CPU: FindHotspot, then the plain gather. GPU: MrdHotspot (one thread ->
// a 1 x 1 world (x, y, Lmax)) then MrdGatherTracked (the gather kernel with
// p0, p1, p4 taken from that world). Several flares: FindHotspots +
// TrackedFlaresRender / MrdHotspots (-> a 4 x 1 world, w = 1 per found spot)
// + MrdGatherTrackedMulti (lights summed, one composite). Hosts pad globally (the search sees the
// whole layer, whatever the ROI) and clip the output to the layer.
#pragma once

#include "aegl/gather_effect.h"
#include "mrd/hotspot.h"

namespace aegl {

struct HotspotTrack {
    mrd::HotspotArgs h;
    float off_x = 0.f, off_y = 0.f;  // light = spot + offset (render px)
    float min_b = 0.f;               // HotspotFade threshold
    int flares = 1;                  // > 1: one flare per spot (FindHotspots), lights summed
    int sep = 4;                     // spot separation (grid cells)
};

template <class P>
void TrackedFlaresCpu(const CpuCtx& ctx, const mrd::GatherArgs& a, const HotspotTrack& t) {
    float x[mrd::kHotspotMaxSpots], y[mrd::kHotspotMaxSpots], l[mrd::kHotspotMaxSpots], f[mrd::kHotspotMaxSpots];
    const mrd::ConstView<P> src = SrcView<P>(ctx.src);
    const int n = mrd::FindHotspots(src, t.h, t.flares, t.sep, x, y, l);
    // Flare k fades below Min Brightness and dims with (L_k / L_0)^2 (spot 0 is the brightest).
    for (int k = 0; k < n; ++k) {
        const float rel = l[0] > 0.f ? l[k] / l[0] : 1.f;
        f[k] = mrd::HotspotFade(l[k], t.min_b) * (rel * rel);
    }
    mrd::TrackedFlaresRender(src, DstView<P>(ctx.dst), a, n, x, y, f, t.off_x, t.off_y, a.p[28] > 0.5f);
}

inline PF_Err RunTrackedGatherCpu(const CpuCtx& ctx, mrd::GatherArgs a, HotspotTrack t) {
    t.h.cx0 = (int)a.layer_x0 - ctx.origin_x;
    t.h.cy0 = (int)a.layer_y0 - ctx.origin_y;
    if (t.flares > 1) {
        a.origin_x = ctx.origin_x;
        a.origin_y = ctx.origin_y;
        switch (ctx.format) {
            case PF_PixelFormat_ARGB32:
                TrackedFlaresCpu<mrd::Px8>(ctx, a, t);
                return PF_Err_NONE;
            case PF_PixelFormat_ARGB64:
                TrackedFlaresCpu<mrd::Px16>(ctx, a, t);
                return PF_Err_NONE;
            case PF_PixelFormat_ARGB128:
                TrackedFlaresCpu<mrd::PxF>(ctx, a, t);
                return PF_Err_NONE;
            default:
                return PF_Err_UNRECOGNIZED_PARAM_TYPE;
        }
    }
    float x = 0.f, y = 0.f, l = 0.f;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::FindHotspot(SrcView<mrd::Px8>(ctx.src), t.h, &x, &y, &l);
            break;
        case PF_PixelFormat_ARGB64:
            mrd::FindHotspot(SrcView<mrd::Px16>(ctx.src), t.h, &x, &y, &l);
            break;
        case PF_PixelFormat_ARGB128:
            mrd::FindHotspot(SrcView<mrd::PxF>(ctx.src), t.h, &x, &y, &l);
            break;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
    a.p[0] = x + t.off_x;
    a.p[1] = y + t.off_y;
    a.p[4] = a.p[4] * mrd::HotspotFade(l, t.min_b);
    return RunGatherCpu(ctx, a);
}

inline PF_Err RunTrackedGatherGpu(const GpuCtx& ctx, const mrd::GatherArgs& a, const HotspotTrack& t) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const bool multi = t.flares > 1;
    PF_EffectWorld* tw = nullptr;
    PF_Err err = GpuCreateWorld(ctx, multi ? mrd::kHotspotMaxSpots : 1, 1, &tw);
    if (!err) {
        mrd::MrdHotspotValues hv;
        hv.srcPitch = (int)(ctx.src->rowbytes / kBpp);
        hv.tPitch = (int)(tw->rowbytes / kBpp);
        hv.in16f = 0;
        hv.srcW = ctx.src->width;
        hv.srcH = ctx.src->height;
        hv.lw = t.h.lw;
        hv.lh = t.h.lh;
        hv.gx = t.h.gx;
        hv.gy = t.h.gy;
        hv.box = t.h.box;
        hv.cx0 = (int)a.layer_x0 - ctx.origin_x;
        hv.cy0 = (int)a.layer_y0 - ctx.origin_y;
        mrd::MrdGatherTValues gv;
        FillGatherValues(ctx, a, gv.g);
        gv.trackOffX = t.off_x;
        gv.trackOffY = t.off_y;
        gv.minB = t.min_b;
        mrd::MrdHotspotsValues hm;
        hm.h = hv;
        hm.n = t.flares;
        hm.sep = t.sep;
        mrd::MrdGatherTMValues gm;
        gm.t = gv;
        gm.spots = mrd::kHotspotMaxSpots;
        GpuDispatch d[2];
        if (multi) {
            d[0] = {"MrdHotspots", 1u, 1u, {ctx.src, tw, nullptr, nullptr}, 2, &hm, sizeof(hm)};
            d[1] = {"MrdGatherTrackedMulti", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
                    {ctx.src, tw, ctx.dst, nullptr}, 3, &gm, sizeof(gm)};
        } else {
            d[0] = {"MrdHotspot", 1u, 1u, {ctx.src, tw, nullptr, nullptr}, 2, &hv, sizeof(hv)};
            d[1] = {"MrdGatherTracked", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
                    {ctx.src, tw, ctx.dst, nullptr}, 3, &gv, sizeof(gv)};
        }
        err = GpuRun(ctx, d, 2);
    }
    const PF_Err e2 = tw ? GpuDisposeWorld(ctx, tw) : PF_Err_NONE;
    return err ? err : e2;
}

}  // namespace aegl
