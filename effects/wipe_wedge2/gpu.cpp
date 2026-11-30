// T8-06 MRD Double Wedge Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_wedge2 {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdMultiWedgeWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::MultiWedgeWipeArgs a = Decode(rec);
    mrd::MrdMultiWedgeWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.startRad = a.start_rad;
    v.count = a.count;
    return aegl::RunWipeGpu(ctx, "MrdMultiWedgeWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_wedge2
