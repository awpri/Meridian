// T2-09 MRD Z Glow — GPU dispatch (shared glow-family kernels + depth slices).
#include "render.h"

#include "aegl/depth_source.h"
#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_z_glow {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGlowExtract", "MrdChanBlurH", "MrdGlowBlurV", "MrdGlowDown",
                                         "MrdGlowUp", "MrdGlowComposite", "MrdGlowZSlice", "MrdDepthDown",
                                         "MrdDepthTemporal", "MrdDepthCue", "MrdDepthSky", "MrdDepthLumaRow",
                                         "MrdDepthGainStat", "MrdDepthGainApply", "MrdFlowDown", "MrdFlowCoarse",
                                         "MrdFlowRefine", "MrdDepthParSmooth", "MrdDepthParStats", "MrdDepthParCell",
                                         "MrdDepthRows", "MrdDepthGlobal", "MrdDepthFuse", "MrdDepthGuideH",
                                         "MrdDepthGuideAB", "MrdDepthApply"};
const int kMetalKernelCount = 26;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::GlowFxArgs a = Decode(rec);
    const int source = Source(rec);
    if (aegl::DepthSourceEstimated(source))  // the depth plane: the source's size and placement, far = white
        return aegl::WithEstimatedDepthGpu(ctx, rec, source,
                                           [&](const aegl::GpuCtx& c) { return aegl::RunGlowFxGpu(c, a); });
    if (source == aegl::kDepthSrcLayer && !ctx.src2) a.c[0] = 0.f;  // no Depth layer: no depth, nothing to glow
    return aegl::RunGlowFxGpu(ctx, a);
}

}  // namespace fx_z_glow
