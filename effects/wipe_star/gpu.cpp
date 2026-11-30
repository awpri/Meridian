// T8-04 MRD Star Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_star {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdStarWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::StarWipeArgs a = Decode(rec);
    mrd::MrdStarWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.invMaxDist = a.inv_maxdist;
    v.points = a.points;
    v.depth = a.depth;
    v.rotRad = a.rot_rad;
    v.sharp = a.sharp;
    return aegl::RunWipeGpu(ctx, "MrdStarWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_star
