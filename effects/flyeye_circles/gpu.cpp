// T3-37 MRD Fly's Eye Circles — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_flyeye_circles {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdFlyEye"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::FlyEyeArgs a = Decode(rec);
    mrd::MrdFlyEyeValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.mode = a.mode;
    v.cx = a.cx; v.cy = a.cy; v.cw = a.cw; v.ch = a.ch;
    v.invZoom = a.inv_zoom; v.follow = a.follow; v.inX = a.in_x; v.inY = a.in_y;
    v.radius = a.radius; v.background = a.background;
    return aegl::RunWarpGpu(ctx, "MrdFlyEye", &v, sizeof(v));
}

}  // namespace fx_flyeye_circles
