// T8-14 MRD Moire Wipe — CPU render.
#include "render.h"

#include <cmath>

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_moire {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::MoireWipeRender<mrd::Px8>,
                            mrd::MoireWipeRender<mrd::Px16>, mrd::MoireWipeRender<mrd::PxF>);
}

}  // namespace

mrd::MoireWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_moire_gen;
    mrd::MoireWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    const float cx = (float)rec.v[kParam_Center];
    const float cy = (float)rec.v2[kParam_Center];
    a.freq = (float)rec.v[kParam_Frequency];

    float lw, lh;
    aegl::WipeLayerDims(rec, &lw, &lh);
    // Separation is a % of the frame's smaller side; angle 0 = straight up
    // (suite convention), so shift atan2-space by -90 degrees like the clock.
    const float rad =
        (float)rec.v[kParam_SeparationAngle] * 0.01745329251994f - 1.57079632679f;
    const float half =
        (float)rec.v[kParam_Separation] * 0.01f * (lw < lh ? lw : lh) * 0.5f;
    const float dx = std::cos(rad) * half, dy = std::sin(rad) * half;
    a.c1x = cx - dx;
    a.c1y = cy - dy;
    a.c2x = cx + dx;
    a.c2y = cy + dy;

    float maxd = 0.f;
    const float xs[2] = {0.f, lw}, ys[2] = {0.f, lh};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) {
            const float ex = xs[i] - cx, ey = ys[j] - cy;
            const float d = std::sqrt(ex * ex + ey * ey);
            if (d > maxd) maxd = d;
        }
    a.inv_maxdist = 1.f / (maxd > 1e-3f ? maxd : 1e-3f);
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_moire_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_moire
