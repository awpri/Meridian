// T3-09 MRD Water Drops — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_drops {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdDropsWarp", "MrdHotspots", "MrdDropsWarpTracked"};
const int kMetalKernelCount = 3;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::DropsWarpArgs a = Decode(rec);
    const DropCenters dc = DecodeCenters(rec);
    if (dc.from_layer && !ctx.src2) a.count = 0;  // no Centers layer: no drops
    mrd::MrdDropsWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.count = a.count;
    v.cx0 = a.cx[0]; v.cy0 = a.cy[0]; v.amp0 = a.amp[0]; v.ph0 = a.phase[0];
    v.cx1 = a.cx[1]; v.cy1 = a.cy[1]; v.amp1 = a.amp[1]; v.ph1 = a.phase[1];
    v.cx2 = a.cx[2]; v.cy2 = a.cy[2]; v.amp2 = a.amp[2]; v.ph2 = a.phase[2];
    v.cx3 = a.cx[3]; v.cy3 = a.cy[3]; v.amp3 = a.amp[3]; v.ph3 = a.phase[3];
    v.cx4 = a.cx[4]; v.cy4 = a.cy[4]; v.amp4 = a.amp[4]; v.ph4 = a.phase[4];
    v.cx5 = a.cx[5]; v.cy5 = a.cy[5]; v.amp5 = a.amp[5]; v.ph5 = a.phase[5];
    v.k = a.k; v.decay = a.decay;
    v.invDsx = a.inv_dsx; v.invDsy = a.inv_dsy; v.dsx = a.dsx; v.dsy = a.dsy;
    if (!dc.from_layer || !ctx.src2) return aegl::RunWarpGpu(ctx, "MrdDropsWarp", &v, sizeof(v));
    // Centers layer: MrdHotspots (one thread -> 6 spots) then the tracked warp.
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    PF_EffectWorld* tw = nullptr;
    PF_Err err = aegl::GpuCreateWorld(ctx, mrd::kHotspotMaxSpots, 1, &tw);
    if (!err) {
        mrd::MrdHotspotsValues hv;
        hv.h.srcPitch = (int)(ctx.src2->rowbytes / kBpp);
        hv.h.tPitch = (int)(tw->rowbytes / kBpp);
        hv.h.in16f = 0;
        hv.h.srcW = ctx.src2->width;
        hv.h.srcH = ctx.src2->height;
        hv.h.lw = dc.h.lw;
        hv.h.lh = dc.h.lh;
        hv.h.gx = dc.h.gx;
        hv.h.gy = dc.h.gy;
        hv.h.box = dc.h.box;
        hv.h.cx0 = (int)a.c.layer_x0 - ctx.origin2_x;
        hv.h.cy0 = (int)a.c.layer_y0 - ctx.origin2_y;
        hv.n = mrd::kHotspotMaxSpots;
        hv.sep = dc.sep;
        mrd::MrdDropsWarpTValues tv;
        tv.d = v;
        tv.thrC = dc.thr;
        tv.denC = dc.den;
        aegl::GpuDispatch d[2];
        d[0] = {"MrdHotspots", 1u, 1u, {ctx.src2, tw, nullptr, nullptr}, 2, &hv, sizeof(hv)};
        d[1] = {"MrdDropsWarpTracked", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
                {ctx.src, tw, ctx.dst, nullptr}, 3, &tv, sizeof(tv)};
        err = aegl::GpuRun(ctx, d, 2);
    }
    const PF_Err e2 = tw ? aegl::GpuDisposeWorld(ctx, tw) : PF_Err_NONE;
    return err ? err : e2;
}

}  // namespace fx_warp_drops
