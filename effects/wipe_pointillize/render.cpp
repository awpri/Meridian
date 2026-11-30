// T8-15 MRD Pointillize Wipe — CPU render.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_pointillize {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::PointillizeWipeRender<mrd::Px8>,
                            mrd::PointillizeWipeRender<mrd::Px16>,
                            mrd::PointillizeWipeRender<mrd::PxF>);
}

}  // namespace

mrd::PointillizeWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_pointillize_gen;
    mrd::PointillizeWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    a.cell = (float)rec.v[kParam_CellSize];
    a.anim = (int)rec.v[kParam_Animation];
    a.shape = (int)rec.v[kParam_PointShape];
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_pointillize_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_pointillize
