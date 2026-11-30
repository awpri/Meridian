// T8-48 MRD Through Puddle — GPU dispatch: the engine per side into scratch worlds,
// then MrdThroughMix (aegl/through_effect.h).
#include "render.h"

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "aegl/warp_effect.h"

namespace fx_through_puddle {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdPuddleWarp", "MrdThroughMix"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::PuddleWarpArgs a = Decode(rec);
    return aegl::RunThroughGpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::GpuCtx& sub) -> PF_Err {
                                   mrd::MrdPuddleWarpValues v;
                                   aegl::FillWarpPrefix(v.p, sub, a.c);
                                   v.cx = a.cx; v.cy = a.cy;
                                   v.invDsx = a.inv_dsx; v.invDsy = a.inv_dsy;
                                   v.dsx = a.dsx; v.dsy = a.dsy;
                                   v.amp = a.amp; v.k = a.k; v.phase = a.phase;
                                   v.rIn = a.r_in; v.softIn = a.soft_in; v.rOut = a.r_out; v.softOut = a.soft_out;
                                   return aegl::RunWarpGpu(sub, "MrdPuddleWarp", &v, sizeof(v));
                               });
}

}  // namespace fx_through_puddle
