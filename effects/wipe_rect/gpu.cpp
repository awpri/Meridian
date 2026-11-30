// T8-03 MRD Rectangle Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_rect {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdRectWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::RectWipeArgs a = Decode(rec);
    mrd::MrdRectWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.invHx = a.inv_hx;
    v.invHy = a.inv_hy;
    return aegl::RunWipeGpu(ctx, "MrdRectWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_rect
