// FBM organic wipe (shared core; this effect = one manifest flavor) — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_plasma {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdFbmWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::FbmWipeArgs a = Decode(rec);
    mrd::MrdFbmWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.scale = a.scale;
    v.octaves = a.octaves;
    v.distort = a.distort;
    v.salt = (int)a.salt;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    return aegl::RunWipeGpu(ctx, "MrdFbmWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_plasma
