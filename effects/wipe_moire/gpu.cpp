// T8-14 MRD Moire Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_moire {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdMoireWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::MoireWipeArgs a = Decode(rec);
    mrd::MrdMoireWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.c1x = a.c1x;
    v.c1y = a.c1y;
    v.c2x = a.c2x;
    v.c2y = a.c2y;
    v.freq = a.freq;
    v.invMaxDist = a.inv_maxdist;
    return aegl::RunWipeGpu(ctx, "MrdMoireWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_moire
