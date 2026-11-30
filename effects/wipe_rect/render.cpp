// T8-03 MRD Rectangle Wipe — CPU render (transition engine, Chebyshev field).
#include "render.h"

#include <algorithm>

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_rect {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::RectWipeRender<mrd::Px8>,
                            mrd::RectWipeRender<mrd::Px16>, mrd::RectWipeRender<mrd::PxF>);
}

}  // namespace

mrd::RectWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_rect_gen;
    mrd::RectWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    float lw, lh;
    aegl::WipeLayerDims(rec, &lw, &lh);
    // Normalize per axis to the FARTHEST frame edge so field 1 completes.
    a.inv_hx = 1.f / std::max(std::max(a.cx, lw - a.cx), 1e-3f);
    a.inv_hy = 1.f / std::max(std::max(a.cy, lh - a.cy), 1e-3f);
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_rect_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_rect
