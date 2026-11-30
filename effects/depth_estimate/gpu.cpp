// MRD Depth Estimate — GPU dispatch (the depth engine's chain: aegl/depth_effect.h).
#include "render.h"

#include "aegl/depth_effect.h"
#include "aegl/depth_source.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_depth_estimate {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdDepthDown", "MrdDepthTemporal", "MrdDepthCue", "MrdDepthSky",
                                         "MrdDepthLumaRow", "MrdDepthGainStat", "MrdDepthGainApply", "MrdFlowDown",
                                         "MrdFlowCoarse", "MrdFlowRefine", "MrdDepthParSmooth", "MrdDepthParStats",
                                         "MrdDepthParCell", "MrdDepthRows", "MrdDepthGlobal", "MrdDepthFuse",
                                         "MrdDepthGuideH", "MrdDepthGuideAB", "MrdDepthApply"};
const int kMetalKernelCount = 19;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const aegl::DepthEstimator est(Source(rec));
    return aegl::RunDepthGpu(ctx, Decode(rec), est.Gpu());  // Gpu(): null (the all-device chain) unless the network is ready
}

}  // namespace fx_depth_estimate
