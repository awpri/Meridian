// T8-05 MRD Wedge Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_wedge {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdWedgeWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::WedgeWipeArgs a = Decode(rec);
    mrd::MrdWedgeWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.startRad = a.start_rad;
    return aegl::RunWipeGpu(ctx, "MrdWedgeWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_wedge
