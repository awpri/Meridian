// T8-08 MRD Stripes Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_stripes {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdStripesWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::StripesWipeArgs a = Decode(rec);
    mrd::MrdStripesWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.dirX = a.dx;
    v.dirY = a.dy;
    v.projMin = a.proj_min;
    v.invProjRange = a.inv_proj_range;
    v.stripes = a.stripes;
    return aegl::RunWipeGpu(ctx, "MrdStripesWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_stripes
