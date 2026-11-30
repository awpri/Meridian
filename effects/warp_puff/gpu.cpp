// T3-15 MRD Puff — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_puff {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdPuffWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::PuffWarpArgs a = Decode(rec);
    mrd::MrdPuffWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.amountX = a.amount_x;
    v.amountY = a.amount_y;
    v.dist = a.dist;
    return aegl::RunWarpGpu(ctx, "MrdPuffWarp", &v, sizeof(v));
}

}  // namespace fx_warp_puff
