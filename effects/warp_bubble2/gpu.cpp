// T3-06 MRD Bubble Warp 2 — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_bubble2 {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdBubbleWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::BubbleWarpArgs a = Decode(rec);
    mrd::MrdBubbleWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.count = a.count;
    v.cell0 = a.cell[0]; v.amp0 = a.amp[0]; v.shx0 = a.shx[0]; v.shy0 = a.shy[0];
    v.oct0 = a.octaves[0]; v.salt0 = (int)a.salt[0];
    v.cell1 = a.cell[1]; v.amp1 = a.amp[1]; v.shx1 = a.shx[1]; v.shy1 = a.shy[1];
    v.oct1 = a.octaves[1]; v.salt1 = (int)a.salt[1];
    v.invDsx = a.inv_dsx; v.invDsy = a.inv_dsy; v.dsx = a.dsx; v.dsy = a.dsy;
    return aegl::RunWarpGpu(ctx, "MrdBubbleWarp", &v, sizeof(v));
}

}  // namespace fx_warp_bubble2
