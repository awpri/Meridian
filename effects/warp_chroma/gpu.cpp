// T3-07 MRD Chroma Warp — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_chroma {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdChromaWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::ChromaWarpArgs a = Decode(rec);
    mrd::MrdChromaWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.bands = a.bands;
    v.cx = a.cx; v.cy = a.cy;
    v.s0 = a.s0; v.s1 = a.s1; v.r0 = a.r0; v.r1 = a.r1;
    v.normR = a.norm_r; v.normG = a.norm_g; v.normB = a.norm_b;
    return aegl::RunWarpGpu(ctx, "MrdChromaWarp", &v, sizeof(v));
}

}  // namespace fx_warp_chroma
