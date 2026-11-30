// T8-04 MRD Star Wipe — CPU render.
#include "render.h"

#include <cmath>

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_star {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::StarWipeRender<mrd::Px8>,
                            mrd::StarWipeRender<mrd::Px16>, mrd::StarWipeRender<mrd::PxF>);
}

}  // namespace

mrd::StarWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_star_gen;
    mrd::StarWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    a.points = (float)rec.v[kParam_Points];
    a.depth = (float)rec.v[kParam_Pointiness] / 100.f;  // 0..0.9
    a.sharp = (float)rec.v[kParam_Sharpness];
    a.rot_rad = (float)rec.v[kParam_Rotation] * 0.01745329251994f - 1.57079632679f;

    float lw, lh;
    aegl::WipeLayerDims(rec, &lw, &lh);
    float maxd = 0.f;
    const float xs[2] = {0.f, lw}, ys[2] = {0.f, lh};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) {
            const float dx = xs[i] - a.cx, dy = ys[j] - a.cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d > maxd) maxd = d;
        }
    a.inv_maxdist = 1.f / (maxd > 1e-3f ? maxd : 1e-3f);
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_star_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_star
