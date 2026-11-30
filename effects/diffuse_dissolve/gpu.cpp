// T8-32 MRD Diffuse Dissolve — GPU dispatch (one kernel gathers both sides).
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_diffuse_dissolve {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdDiffuseDissolve"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::DiffuseDissolveArgs a = Decode(rec);
    mrd::WipeCommon c;
    c.progress = a.progress;
    c.softness = 0.f;
    c.invert = false;
    c.layer_x0 = a.layer_x0;
    c.layer_y0 = a.layer_y0;
    mrd::MrdDiffuseDissolveValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, c);
    v.amountX = a.amount_x;
    v.amountY = a.amount_y;
    v.salt = (int)a.salt;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    return aegl::RunWipeGpu(ctx, "MrdDiffuseDissolve", b, &v, sizeof(v));
}

}  // namespace fx_diffuse_dissolve
