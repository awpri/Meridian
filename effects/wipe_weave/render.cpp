// T8-18 MRD Weave Wipe — CPU render.
#include "render.h"

#include <cmath>

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_weave {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::WeaveWipeRender<mrd::Px8>,
                            mrd::WeaveWipeRender<mrd::Px16>, mrd::WeaveWipeRender<mrd::PxF>);
}

}  // namespace

mrd::WeaveWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_weave_gen;
    mrd::WeaveWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    a.band = (float)rec.v[kParam_BandSize];
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;

    // Rotate about the FULL-RES frame center (host-side trig; the field stays
    // trig-free). Thread positions normalize against the rotated corner
    // extents so every thread completes exactly at 100% at any angle.
    float lw, lh;
    aegl::WipeLayerDims(rec, &lw, &lh);
    a.cx = lw * a.inv_dsx * 0.5f;
    a.cy = lh * a.inv_dsy * 0.5f;
    const float rad = (float)rec.v[kParam_Angle] * 0.01745329251994f;
    a.cos_r = std::cos(rad);
    a.sin_r = std::sin(rad);
    float xmn = 1e9f, xmx = -1e9f, ymn = 1e9f, ymx = -1e9f;
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) {
            const float ox = i ? a.cx : -a.cx, oy = j ? a.cy : -a.cy;
            const float rx = a.cos_r * ox + a.sin_r * oy;
            const float ry = a.cos_r * oy - a.sin_r * ox;
            if (rx < xmn) xmn = rx;
            if (rx > xmx) xmx = rx;
            if (ry < ymn) ymn = ry;
            if (ry > ymx) ymx = ry;
        }
    a.x_min = xmn;
    a.inv_x_range = 1.f / ((xmx - xmn) > 1e-3f ? (xmx - xmn) : 1e-3f);
    a.y_min = ymn;
    a.inv_y_range = 1.f / ((ymx - ymn) > 1e-3f ? (ymx - ymn) : 1e-3f);
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_weave_gen::kWipeEdgeIdx);
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // clip_output_to_input
        WipeTimeVarying,  // time_varying: Auto Transition, a boiling glow
    };
    return h;
}

}  // namespace fx_wipe_weave
