// T8-02 MRD Checker Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_checker {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdCheckerWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::CheckerWipeArgs a = Decode(rec);
    mrd::MrdCheckerWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cell = a.cell;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.fill = a.fill;
    return aegl::RunWipeGpu(ctx, "MrdCheckerWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_checker
