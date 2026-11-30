// T3-26 MRD Edge Stretch — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_edge_stretch {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdEdgeStretch"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::EdgeStretchArgs a = Decode(rec);
    mrd::MrdEdgeStretchValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.vertical = a.vertical;
    v.extent = a.extent;
    v.halfOut = a.half_out;
    v.halfSrc = a.half_src;
    return aegl::RunWarpGpu(ctx, "MrdEdgeStretch", &v, sizeof(v));
}

}  // namespace fx_warp_edge_stretch
