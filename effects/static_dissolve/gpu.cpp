// T8-51 MRD Static Dissolve — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_static_dissolve {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdStaticDissolve"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::StaticDissolveArgs a = Decode(rec);
    mrd::MrdStaticDissolveValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.style = a.style;
    v.size = a.size;
    v.salt = (int)a.salt;
    v.staticSalt = (int)a.static_salt;
    // Envelope applied host-side (CPU applies the same product in-core).
    v.staticAmount = a.static_amount * mrd::ThroughEnvelope(a.c.progress);
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    return aegl::RunWipeGpu(ctx, "MrdStaticDissolve", b, &v, sizeof(v));
}

}  // namespace fx_static_dissolve
