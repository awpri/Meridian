// T3-25 MRD Tile Scramble — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_tile_scramble {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTileScramble"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::TileScrambleArgs a = Decode(rec);
    mrd::MrdTileScrambleValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.tw = a.tw;
    v.th = a.th;
    v.amount = a.amount;
    v.flip = a.flip;
    v.salt = (int)a.salt;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.dsx = a.dsx;
    v.dsy = a.dsy;
    return aegl::RunWarpGpu(ctx, "MrdTileScramble", &v, sizeof(v));
}

}  // namespace fx_warp_tile_scramble
