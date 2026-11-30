// T8-53 MRD Through Vortex — GPU dispatch: the engine per side into scratch worlds,
// then MrdThroughMix (aegl/through_effect.h).
#include "render.h"

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "aegl/warp_effect.h"

namespace fx_through_vortex {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdVortexWarp", "MrdThroughMix"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::VortexWarpArgs a = Decode(rec);
    return aegl::RunThroughGpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::GpuCtx& sub) -> PF_Err {
                                   mrd::MrdVortexWarpValues v;
                                   aegl::FillWarpPrefix(v.p, sub, a.c);
                                   v.cx = a.cx;
                                   v.cy = a.cy;
                                   v.invRadius = a.inv_radius;
                                   v.twist = a.twist;
                                   v.offset = a.offset;
                                   return aegl::RunWarpGpu(sub, "MrdVortexWarp", &v, sizeof(v));
                               });
}

}  // namespace fx_through_vortex
