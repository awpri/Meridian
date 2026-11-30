// T8-50 MRD Through Shake — GPU dispatch: the engine per side into scratch worlds,
// then MrdThroughMix (aegl/through_effect.h).
#include "render.h"

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "aegl/warp_effect.h"
#include "mrd/noise.h"

namespace fx_through_shake {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTransformWarp", "MrdThroughMix"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::TransformWarpArgs a = Decode(rec);
    return aegl::RunThroughGpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::GpuCtx& sub) -> PF_Err {
                                   mrd::MrdTransformWarpValues v;
                                   aegl::FillWarpPrefix(v.p, sub, a.c);
                                   v.ax = a.ax; v.ay = a.ay; v.px = a.px; v.py = a.py;
                                   v.m00 = a.m00; v.m01 = a.m01; v.m10 = a.m10; v.m11 = a.m11;
                                   return aegl::RunWarpGpu(sub, "MrdTransformWarp", &v, sizeof(v));
                               });
}

}  // namespace fx_through_shake
