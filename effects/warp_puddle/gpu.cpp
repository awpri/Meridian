// T3-14 MRD Puddle — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_puddle {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdPuddleWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::PuddleWarpArgs a = Decode(rec);
    mrd::MrdPuddleWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.cx = a.cx; v.cy = a.cy;
    v.invDsx = a.inv_dsx; v.invDsy = a.inv_dsy;
    v.dsx = a.dsx; v.dsy = a.dsy;
    v.amp = a.amp; v.k = a.k; v.phase = a.phase;
    v.rIn = a.r_in; v.softIn = a.soft_in; v.rOut = a.r_out; v.softOut = a.soft_out;
    return aegl::RunWarpGpu(ctx, "MrdPuddleWarp", &v, sizeof(v));
}

}  // namespace fx_warp_puddle
