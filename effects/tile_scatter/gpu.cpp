// T8-52 MRD Tile Scatter — GPU dispatch (one kernel gathers both sides).
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_tile_scatter {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTileScatter"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::TileScatterArgs a = Decode(rec);
    mrd::WipeCommon c;
    c.progress = a.progress;
    c.softness = 0.f;
    c.invert = false;
    c.layer_x0 = a.layer_x0;
    c.layer_y0 = a.layer_y0;
    mrd::MrdTileScatterValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, c);
    v.tile = a.tile;
    v.spread = a.spread;
    v.shrink = a.shrink;
    v.salt = (int)a.salt;
    v.dsx = a.dsx;
    v.dsy = a.dsy;
    return aegl::RunWipeGpu(ctx, "MrdTileScatter", b, &v, sizeof(v));
}

}  // namespace fx_tile_scatter
