// T8-18 MRD Weave Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_weave {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdWeaveWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::WeaveWipeArgs a = Decode(rec);
    mrd::MrdWeaveWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.band = a.band;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.cosR = a.cos_r;
    v.sinR = a.sin_r;
    v.cx = a.cx;
    v.cy = a.cy;
    v.xMin = a.x_min;
    v.invXRange = a.inv_x_range;
    v.yMin = a.y_min;
    v.invYRange = a.inv_y_range;
    return aegl::RunWipeGpu(ctx, "MrdWeaveWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_weave
