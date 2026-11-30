// T3-12 MRD Perspective — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_perspective {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdHomographyWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::HomographyWarpArgs a = Decode(rec);
    mrd::MrdHomographyWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.h0 = a.h[0]; v.h1 = a.h[1]; v.h2 = a.h[2];
    v.h3 = a.h[3]; v.h4 = a.h[4]; v.h5 = a.h[5];
    v.h6 = a.h[6]; v.h7 = a.h[7]; v.h8 = a.h[8];
    return aegl::RunWarpGpu(ctx, "MrdHomographyWarp", &v, sizeof(v));
}

}  // namespace fx_warp_perspective
