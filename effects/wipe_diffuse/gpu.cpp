// T8-17 MRD Diffuse Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_diffuse {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdDiffuseWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::DiffuseWipeArgs a = Decode(rec);
    mrd::MrdDiffuseWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.salt = (int)a.salt;
    return aegl::RunWipeGpu(ctx, "MrdDiffuseWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_diffuse
