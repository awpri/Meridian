// T3-09 MRD Water Drops — pad + CPU render (warp engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/hotspot_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_warp_drops {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_drops_gen;
    if ((int)rec.v[kParam_CentersFrom] == 2) {
        aegl::WarpGlobalPad(rec, pad_x, pad_y);  // the spot search sees the whole Centers layer
        return;
    }
    // Each drop displaces by at most |amp_i| (full-res px); they add up.
    double amax = 0.0;
    const int n = std::min(std::max((int)(rec.v[kParam_Drops] + 0.5), 1), 6);
    const double st[6] = {rec.v[kParam_Drop1Strength], rec.v[kParam_Drop2Strength], rec.v[kParam_Drop3Strength],
                          rec.v[kParam_Drop4Strength], rec.v[kParam_Drop5Strength], rec.v[kParam_Drop6Strength]};
    for (int i = 0; i < n; ++i) amax += std::fabs(rec.v[kParam_Amplitude] * st[i] / 100.0);
    aegl::WarpBoundedPad(rec, (float)amax * rec.dsx, (float)amax * rec.dsy, rec.v[kParam_Edges], pad_x, pad_y);
}

template <class P>
void CentersFromLayer(const aegl::CpuCtx& ctx, const DropCenters& dc, mrd::DropsWarpArgs& a) {
    float xs[mrd::kHotspotMaxSpots], ys[mrd::kHotspotMaxSpots], ls[mrd::kHotspotMaxSpots];
    mrd::HotspotArgs h = dc.h;
    h.cx0 = (int)a.c.layer_x0 - ctx.origin2_x;
    h.cy0 = (int)a.c.layer_y0 - ctx.origin2_y;
    const int n = mrd::FindHotspots(aegl::SrcView<P>(ctx.src2), h, mrd::kHotspotMaxSpots, dc.sep, xs, ys, ls);
    int nv = 0;
    for (int i = 0; i < 6; ++i) {
        const bool ok = i < n && i < a.count && ls[i] > dc.thr && nv == i;
        if (!ok) continue;
        float s = (ls[i] - dc.thr) / dc.den;
        s = s < 0.f ? 0.f : (s > 1.f ? 1.f : s);
        a.cx[i] = xs[i];
        a.cy[i] = ys[i];
        a.amp[i] = a.amp[i] * s;
        ++nv;
    }
    a.count = nv;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::DropsWarpArgs a = Decode(rec);
    const DropCenters dc = DecodeCenters(rec);
    if (dc.from_layer) {
        if (!ctx.src2) {
            a.count = 0;  // no Centers layer: no drops
        } else if (ctx.format == PF_PixelFormat_ARGB32) {
            CentersFromLayer<mrd::Px8>(ctx, dc, a);
        } else if (ctx.format == PF_PixelFormat_ARGB64) {
            CentersFromLayer<mrd::Px16>(ctx, dc, a);
        } else {
            CentersFromLayer<mrd::PxF>(ctx, dc, a);
        }
    }
    return aegl::RunWarpCpu(ctx, a, mrd::DropsWarpRender<mrd::Px8>, mrd::DropsWarpRender<mrd::Px16>,
                            mrd::DropsWarpRender<mrd::PxF>);
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_warp_drops_gen;
    return rec.v[kParam_PhaseSpeed] != 0.0;
}

}  // namespace

mrd::DropsWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_drops_gen;
    mrd::DropsWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.count = std::min(std::max((int)(rec.v[kParam_Drops] + 0.5), 1), 6);
    a.dsx = rec.dsx > 0.f ? rec.dsx : 1.f;
    a.dsy = rec.dsy > 0.f ? rec.dsy : 1.f;
    a.inv_dsx = 1.f / a.dsx;
    a.inv_dsy = 1.f / a.dsy;
    const float amp = (float)rec.v[kParam_Amplitude];
    const double wl = rec.v[kParam_Wavelength] < 2.0 ? 2.0 : rec.v[kParam_Wavelength];
    a.k = (float)(6.283185307179586 / wl);
    a.decay = (float)(1.0 / std::max(rec.v[kParam_Decay], 1.0));
    const float ph = aegl::WarpRad(rec.v[kParam_Phase] + rec.v[kParam_PhaseSpeed] * rec.time_sec);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.cx[0] = (float)rec.v[kParam_Drop1Center];
    a.cy[0] = (float)rec.v2[kParam_Drop1Center];
    a.amp[0] = amp * (float)(rec.v[kParam_Drop1Strength] / 100.0);
    a.phase[0] = ph + (float)(6.283185307179586 * mrd::Hash01(0u, 5u, seed));
    a.cx[1] = (float)rec.v[kParam_Drop2Center];
    a.cy[1] = (float)rec.v2[kParam_Drop2Center];
    a.amp[1] = amp * (float)(rec.v[kParam_Drop2Strength] / 100.0);
    a.phase[1] = ph + (float)(6.283185307179586 * mrd::Hash01(1u, 5u, seed));
    a.cx[2] = (float)rec.v[kParam_Drop3Center];
    a.cy[2] = (float)rec.v2[kParam_Drop3Center];
    a.amp[2] = amp * (float)(rec.v[kParam_Drop3Strength] / 100.0);
    a.phase[2] = ph + (float)(6.283185307179586 * mrd::Hash01(2u, 5u, seed));
    a.cx[3] = (float)rec.v[kParam_Drop4Center];
    a.cy[3] = (float)rec.v2[kParam_Drop4Center];
    a.amp[3] = amp * (float)(rec.v[kParam_Drop4Strength] / 100.0);
    a.phase[3] = ph + (float)(6.283185307179586 * mrd::Hash01(3u, 5u, seed));
    a.cx[4] = (float)rec.v[kParam_Drop5Center];
    a.cy[4] = (float)rec.v2[kParam_Drop5Center];
    a.amp[4] = amp * (float)(rec.v[kParam_Drop5Strength] / 100.0);
    a.phase[4] = ph + (float)(6.283185307179586 * mrd::Hash01(4u, 5u, seed));
    a.cx[5] = (float)rec.v[kParam_Drop6Center];
    a.cy[5] = (float)rec.v2[kParam_Drop6Center];
    a.amp[5] = amp * (float)(rec.v[kParam_Drop6Strength] / 100.0);
    a.phase[5] = ph + (float)(6.283185307179586 * mrd::Hash01(5u, 5u, seed));
    if ((int)rec.v[kParam_CentersFrom] == 2)
        for (int i = 0; i < 6; ++i) a.amp[i] = amp;  // scaled per spot by its brightness at render
    return a;
}

DropCenters DecodeCenters(const aegl::Recipe& rec) {
    using namespace fx_warp_drops_gen;
    DropCenters dc;
    dc.from_layer = (int)rec.v[kParam_CentersFrom] == 2;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    dc.h.lw = std::max((int)lw, 1);
    dc.h.lh = std::max((int)lh, 1);
    dc.h.gx = 48;
    dc.h.gy = 36;
    dc.h.box = 1;
    dc.sep = 2;
    dc.thr = (float)(std::min(std::max(rec.v[kParam_CenterThreshold], 0.0), 99.0) / 100.0);
    dc.den = std::max(1.f - dc.thr, 1e-3f);
    return dc;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        aegl::WarpClip,  // warps never grow the layer
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_warp_drops
