// T8-10 MRD Dots Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_dots {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdDotsWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::DotsWipeArgs a = Decode(rec);
    mrd::MrdDotsWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cell = a.cell;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    return aegl::RunWipeGpu(ctx, "MrdDotsWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_dots
