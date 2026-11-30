// T2-03 MRD Distance Glow — GPU dispatch (shared glow-family kernels).
#include "render.h"

#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_glow_distance {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGlowExtract", "MrdChanBlurH", "MrdGlowBlurV",
                                          "MrdGlowDown", "MrdGlowUp", "MrdGlowComposite"};
const int kMetalKernelCount = 6;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGlowFxGpu(ctx, Decode(rec));
}

}  // namespace fx_glow_distance
