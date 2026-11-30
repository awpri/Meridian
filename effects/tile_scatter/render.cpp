// T8-52 MRD Tile Scatter — pad + CPU render.
#include "render.h"

#include <cmath>

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_tile_scatter {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    // A covered pixel's source lies within travel + one tile of it; travel
    // peaks for the side whose flight fraction is largest (max(p, 1-p)).
    const mrd::TileScatterArgs a = Decode(rec);
    const float t = a.progress > 0.5f ? a.progress : 1.f - a.progress;
    const float reach_full = (a.spread * t + 1.f) * a.tile;
    *pad_x = (int)std::ceil(reach_full * a.dsx) + 2;
    *pad_y = (int)std::ceil(reach_full * a.dsy) + 2;
}

template <class P>
void Run(const aegl::CpuCtx& ctx, mrd::TileScatterArgs a) {
    a.origin_ax = ctx.origin_x;
    a.origin_ay = ctx.origin_y;
    a.origin_bx = ctx.origin2_x;
    a.origin_by = ctx.origin2_y;
    mrd::ConstView<P> b{};
    if (ctx.src2) b = aegl::SrcView<P>(ctx.src2);
    mrd::TileScatterRender(aegl::SrcView<P>(ctx.src), b, aegl::DstView<P>(ctx.dst), a);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::TileScatterArgs a = Decode(rec);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32: Run<mrd::Px8>(ctx, a); return PF_Err_NONE;
        case PF_PixelFormat_ARGB64: Run<mrd::Px16>(ctx, a); return PF_Err_NONE;
        case PF_PixelFormat_ARGB128: Run<mrd::PxF>(ctx, a); return PF_Err_NONE;
        default: return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::TileScatterArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_tile_scatter_gen;
    mrd::TileScatterArgs a;
    const float p = (float)rec.v[kParam_Progress] / 100.f;
    a.progress = p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
    const float tile = (float)rec.v[kParam_TileSize];
    a.tile = tile < 4.f ? 4.f : tile;
    const float spread = (float)rec.v[kParam_Spread];
    a.spread = spread < 0.f ? 0.f : (spread > 3.f ? 3.f : spread);
    a.shrink = (float)rec.v[kParam_Shrink] / 100.f;
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.dsx = rec.dsx > 0.f ? rec.dsx : 1.f;
    a.dsy = rec.dsy > 0.f ? rec.dsy : 1.f;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // clip_output_to_input — clipping would drop the B side
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_tile_scatter
