// T5-11 MRD Z Comp — GPU dispatch (MrdZMask, MrdZComp).
#include "render.h"

#include "aegl/depth_source.h"
#include "aegl/zcomp_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_z_comp {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdZMask", "MrdZComp", "MrdDepthDown", "MrdDepthTemporal", "MrdDepthCue",
                                         "MrdDepthSky", "MrdDepthLumaRow", "MrdDepthGainStat", "MrdDepthGainApply",
                                         "MrdFlowDown", "MrdFlowCoarse", "MrdFlowRefine", "MrdDepthParSmooth",
                                         "MrdDepthParStats", "MrdDepthParCell", "MrdDepthRows", "MrdDepthGlobal",
                                         "MrdDepthFuse", "MrdDepthGuideH", "MrdDepthGuideAB", "MrdDepthApply"};
const int kMetalKernelCount = 21;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::ZCompArgs a = Decode(rec);
    const int source = Source(rec);
    if (!aegl::DepthSourceEstimated(source)) return aegl::RunZCompGpu(ctx, a);
    // Depth A = the estimate of this layer (aux 0), Depth B = the estimate of Layer B (aux 1; an unconnected B has none).
    return aegl::WithEstimatedDepthGpu(
        ctx, rec, source,
        [&](const aegl::GpuCtx& ca) {
            return aegl::WithEstimatedDepthGpu(
                ca, rec, source, [&](const aegl::GpuCtx& cb) { return aegl::RunZCompGpu(cb, a); },
                aegl::kDepthOfLayerB, 1);
        },
        aegl::kDepthOfInput, 0);
}

}  // namespace fx_z_comp
