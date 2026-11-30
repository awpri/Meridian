// T8-54 MRD Through Waves — GPU dispatch: the engine per side into scratch worlds,
// then MrdThroughMix (aegl/through_effect.h).
#include "render.h"

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "aegl/warp_effect.h"

namespace fx_through_waves {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdWavesWarp", "MrdThroughMix"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::WavesWarpArgs a = Decode(rec);
    return aegl::RunThroughGpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::GpuCtx& sub) -> PF_Err {
                                   mrd::MrdWavesWarpValues v;
                                   aegl::FillWarpPrefix(v.p, sub, a.c);
                                   v.count = a.count;
                                   v.dx0 = a.dx[0]; v.dy0 = a.dy[0]; v.nx0 = a.nx[0]; v.ny0 = a.ny[0];
                                   v.k0 = a.k[0]; v.phase0 = a.phase[0]; v.amp0 = a.amp[0];
                                   v.dx1 = a.dx[1]; v.dy1 = a.dy[1]; v.nx1 = a.nx[1]; v.ny1 = a.ny[1];
                                   v.k1 = a.k[1]; v.phase1 = a.phase[1]; v.amp1 = a.amp[1];
                                   v.invDsx = a.inv_dsx;
                                   v.invDsy = a.inv_dsy;
                                   return aegl::RunWarpGpu(sub, "MrdWavesWarp", &v, sizeof(v));
                               });
}

}  // namespace fx_through_waves
