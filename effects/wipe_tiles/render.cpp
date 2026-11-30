// T8-09 MRD Tiles Wipe — CPU render.
#include "render.h"

#include <cmath>

#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_tiles {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWipeCpu(ctx, Decode(rec), mrd::TilesWipeRender<mrd::Px8>,
                            mrd::TilesWipeRender<mrd::Px16>, mrd::TilesWipeRender<mrd::PxF>);
}

}  // namespace

mrd::TilesWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_tiles_gen;
    mrd::TilesWipeArgs a;
    aegl::FillWipeCommon(a.c, rec, rec.v[kParam_Progress], rec.v[kParam_Softness],
                         rec.v[kParam_Invert] != 0.0);
    {  // the edge block: border, glow, timing gradient, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.c.progress, &a.c.e);
    }
    a.cell = (float)rec.v[kParam_CellSize];
    a.fill = (int)rec.v[kParam_TileFill];
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;

    // Diagonal cascade normalization over the frame's tile grid (full-res).
    float lw, lh;
    aegl::WipeLayerDims(rec, &lw, &lh);
    const float cell = a.cell > 1.f ? a.cell : 1.f;
    const float nx = std::ceil(lw * a.inv_dsx / cell);
    const float ny = std::ceil(lh * a.inv_dsy / cell);
    const float diag = nx + ny - 1.f;
    a.inv_diag = 1.f / (diag > 1.f ? diag : 1.f);
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_tiles_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_tiles
