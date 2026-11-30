// T3-13 MRD Polar Warp — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_polar {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdPolarWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::PolarWarpArgs a = Decode(rec);
    mrd::MrdPolarWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.mode = a.mode;
    v.cx = a.cx;
    v.cy = a.cy;
    v.rIn = a.r_in;
    v.rOut = a.r_out;
    v.angle = a.angle;
    v.repeats = a.repeats;
    v.fw = a.fw;
    v.fh = a.fh;
    return aegl::RunWarpGpu(ctx, "MrdPolarWarp", &v, sizeof(v));
}

}  // namespace fx_warp_polar
