// T3-28 MRD Warped Mirror — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_warp_mirror {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdMirrorWarp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::MirrorWarpArgs a = Decode(rec);
    mrd::MrdMirrorWarpValues v;
    aegl::FillWarpPrefix(v.p, ctx, a.c);
    v.px = a.px; v.py = a.py; v.cs = a.cs; v.sn = a.sn; v.side = a.side; v.stretch = a.stretch;
    v.amp = a.amp; v.k = a.k; v.phase = a.phase; v.growth = a.growth; v.invDs = a.inv_ds; v.ds = a.ds;
    return aegl::RunWarpGpu(ctx, "MrdMirrorWarp", &v, sizeof(v));
}

}  // namespace fx_warp_mirror
