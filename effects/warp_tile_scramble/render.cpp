// T3-25 MRD Tile Scramble — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_tile_scramble {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_tile_scramble_gen;
    // Offset up to Amount, plus up to one tile when flipping within the tile.
    const double fx = rec.v[kParam_Amount] + (rec.v[kParam_Flip] != 0.0 ? rec.v[kParam_TileWidth] : 0.0);
    const double fy = rec.v[kParam_Amount] + (rec.v[kParam_Flip] != 0.0 ? rec.v[kParam_TileHeight] : 0.0);
    aegl::WarpBoundedPad(rec, (float)(fx * rec.dsx), (float)(fy * rec.dsy), rec.v[kParam_Edges],
                         pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::TileScrambleRender<mrd::Px8>, mrd::TileScrambleRender<mrd::Px16>,
                            mrd::TileScrambleRender<mrd::PxF>);
}

}  // namespace

mrd::TileScrambleArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_tile_scramble_gen;
    mrd::TileScrambleArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.dsx = rec.dsx > 0.f ? rec.dsx : 1.f;
    a.dsy = rec.dsy > 0.f ? rec.dsy : 1.f;
    a.inv_dsx = 1.f / a.dsx;
    a.inv_dsy = 1.f / a.dsy;
    a.tw = (float)(rec.v[kParam_TileWidth] < 2.0 ? 2.0 : rec.v[kParam_TileWidth]);
    a.th = (float)(rec.v[kParam_TileHeight] < 2.0 ? 2.0 : rec.v[kParam_TileHeight]);
    a.amount = (float)rec.v[kParam_Amount];
    a.flip = rec.v[kParam_Flip] != 0.0 ? 1 : 0;
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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
        aegl::WarpClip,  // warps never grow the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_warp_tile_scramble
