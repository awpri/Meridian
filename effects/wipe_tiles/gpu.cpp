// T8-09 MRD Tiles Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_tiles {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTilesWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::TilesWipeArgs a = Decode(rec);
    mrd::MrdTilesWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cell = a.cell;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.invDiag = a.inv_diag;
    v.fill = a.fill;
    return aegl::RunWipeGpu(ctx, "MrdTilesWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_tiles
