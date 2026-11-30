// T8-15 MRD Pointillize Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_pointillize {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdPointillizeWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::PointillizeWipeArgs a = Decode(rec);
    mrd::MrdPointillizeWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cell = a.cell;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.salt = (int)a.salt;
    v.anim = a.anim;
    v.shape = a.shape;
    return aegl::RunWipeGpu(ctx, "MrdPointillizeWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_pointillize
