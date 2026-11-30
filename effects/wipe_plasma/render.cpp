// FBM organic wipe (shared core; this effect = one manifest flavor) — CPU render.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_plasma {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::FbmWipeRender<mrd::Px8>,
                            mrd::FbmWipeRender<mrd::Px16>, mrd::FbmWipeRender<mrd::PxF>);
}

}  // namespace

mrd::FbmWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_plasma_gen;
    mrd::FbmWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    a.scale = (float)rec.v[kParam_Scale];
    const int oct = (int)rec.v[kParam_Detail];
    a.octaves = oct < 1 ? 1 : (oct > 6 ? 6 : oct);
    a.distort = (float)rec.v[kParam_Distort];
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_plasma_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_plasma
