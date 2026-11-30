// T9-03 MRD Edge Flash — GPU dispatch (shared glow-family kernels + edge flash).
#include "render.h"

#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_edge_flash {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGlowExtract", "MrdChanBlurH", "MrdGlowBlurV",
                                          "MrdGlowDown", "MrdGlowUp", "MrdGlowComposite",
                                          "MrdGlowFlashBack", "MrdGlowFlashMix", "MrdGlowFlashBase"};
const int kMetalKernelCount = 9;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGlowFxGpu(ctx, Decode(rec));
}

}  // namespace fx_edge_flash
