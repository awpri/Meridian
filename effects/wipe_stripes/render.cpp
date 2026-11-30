// T8-08 MRD Stripes Wipe — CPU render (transition engine, cyclic projection field).
#include "render.h"

#include <cmath>

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_stripes {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::StripesWipeRender<mrd::Px8>,
                            mrd::StripesWipeRender<mrd::Px16>,
                            mrd::StripesWipeRender<mrd::PxF>);
}

}  // namespace

mrd::StripesWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_stripes_gen;
    mrd::StripesWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    a.stripes = (float)rec.v[kParam_Stripes];

    // Travel direction (matches Line Wipe): 0 = downward, 90 = left -> right.
    const float rad = (float)rec.v[kParam_Angle] * 0.01745329251994f;
    a.dx = std::sin(rad);
    a.dy = std::cos(rad);

    float lw, lh;
    aegl::WipeLayerDims(rec, &lw, &lh);
    float pmin = 0.f, pmax = 0.f;
    const float xs[2] = {0.f, lw}, ys[2] = {0.f, lh};
    bool first = true;
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) {
            const float p = xs[i] * a.dx + ys[j] * a.dy;
            if (first || p < pmin) pmin = p;
            if (first || p > pmax) pmax = p;
            first = false;
        }
    a.proj_min = pmin;
    a.inv_proj_range = 1.f / (pmax - pmin > 1e-3f ? pmax - pmin : 1e-3f);
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_stripes_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_stripes
