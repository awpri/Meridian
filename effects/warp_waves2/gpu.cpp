// T3-20 MRD Waves 2 — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_waves2 {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdWavesWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::WavesWarpArgs a = Decode(rec);
    mrd::MrdWavesWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.count = a.count;
    v.dx0 = a.dx[0]; v.dy0 = a.dy[0]; v.nx0 = a.nx[0]; v.ny0 = a.ny[0];
    v.k0 = a.k[0]; v.phase0 = a.phase[0]; v.amp0 = a.amp[0];
    v.dx1 = a.dx[1]; v.dy1 = a.dy[1]; v.nx1 = a.nx[1]; v.ny1 = a.ny[1];
    v.k1 = a.k[1]; v.phase1 = a.phase[1]; v.amp1 = a.amp[1];
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    return aegl::RunWarpGpu(ctx, "MrdWavesWarp", &v, sizeof(v));
}

}  // namespace fx_warp_waves2
