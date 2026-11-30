// T8-11 MRD Rings Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_rings {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdRingsWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::RingsWipeArgs a = Decode(rec);
    mrd::MrdRingsWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.invMaxDist = a.inv_maxdist;
    v.rings = a.rings;
    return aegl::RunWipeGpu(ctx, "MrdRingsWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_rings
