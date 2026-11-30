// T8-06 MRD Double Wedge Wipe — CPU render (MultiWedge core, count 2).
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_wedge2 {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::MultiWedgeWipeRender<mrd::Px8>,
                            mrd::MultiWedgeWipeRender<mrd::Px16>,
                            mrd::MultiWedgeWipeRender<mrd::PxF>);
}

}  // namespace

mrd::MultiWedgeWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_wedge2_gen;
    mrd::MultiWedgeWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    a.start_rad = (float)rec.v[kParam_StartAngle] * 0.01745329251994f - 1.57079632679f;
    a.count = 2.f;
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_wedge2_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_wedge2
