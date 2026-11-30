// T1-08 MRD Z Defocus — GPU dispatch (relief engine: H, V, composite; Depth Source = Estimated first runs the depth engine's chain into a depth plane).
#include "render.h"

#include "aegl/depth_source.h"
#include "aegl/relief_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_z_defocus {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdReliefH", "MrdReliefV", "MrdReliefComposite", "MrdDepthDown",
                                         "MrdDepthTemporal", "MrdDepthCue", "MrdDepthSky", "MrdDepthLumaRow",
                                         "MrdDepthGainStat", "MrdDepthGainApply", "MrdFlowDown", "MrdFlowCoarse",
                                         "MrdFlowRefine", "MrdDepthParSmooth", "MrdDepthParStats", "MrdDepthParCell",
                                         "MrdDepthRows", "MrdDepthGlobal", "MrdDepthFuse", "MrdDepthGuideH",
                                         "MrdDepthGuideAB", "MrdDepthApply"};
const int kMetalKernelCount = 22;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::ReliefArgs a = Decode(rec);
    const int source = Source(rec);
    if (aegl::DepthSourceEstimated(source))  // the depth plane: the source's size and placement, far = white
        return aegl::WithEstimatedDepthGpu(ctx, rec, source,
                                           [&](const aegl::GpuCtx& c) { return aegl::RunReliefGpu(c, a); });
    if (source == aegl::kDepthSrcLayer && !ctx.src2) a.zmax = 0.f;  // no Depth layer: no depth, nothing to defocus
    return aegl::RunReliefGpu(ctx, a);
}

}  // namespace fx_z_defocus
