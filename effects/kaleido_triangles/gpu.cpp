// T3-29 MRD Kaleido Triangles — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_kaleido_triangles {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdKaleido"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::KaleidoArgs a = Decode(rec);
    mrd::MrdKaleidoValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.mode = a.mode;
    v.cx = a.cx; v.cy = a.cy; v.size = a.size; v.mcos = a.mcos; v.msin = a.msin;
    v.slices = a.slices; v.inX = a.in_x; v.inY = a.in_y;
    v.m00 = a.m00; v.m01 = a.m01; v.m10 = a.m10; v.m11 = a.m11;
    v.fw = a.fw; v.fh = a.fh;
    return aegl::RunWarpGpu(ctx, "MrdKaleido", &v, sizeof(v));
}

}  // namespace fx_kaleido_triangles
