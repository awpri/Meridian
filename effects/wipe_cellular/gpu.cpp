// Worley wipe (shared core; this effect = one mode flavor) — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_cellular {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdCellularWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::CellularWipeArgs a = Decode(rec);
    mrd::MrdCellularWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cell = a.cell;
    v.salt = (int)a.salt;
    v.mode = a.mode;
    v.metric = a.metric;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    return aegl::RunWipeGpu(ctx, "MrdCellularWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_cellular
