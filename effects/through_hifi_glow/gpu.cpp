// T8-41 MRD Through Hi-Fi Glow — GPU dispatch: the engine per side into scratch worlds,
// then MrdThroughMix (aegl/through_effect.h).
#include "render.h"

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "aegl/glowfx_effect.h"
#include "mrd/blur.h"

namespace fx_through_hifi_glow {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGlowExtract", "MrdChanBlurH", "MrdGlowBlurV", "MrdGlowDown", "MrdGlowUp", "MrdGlowComposite", "MrdThroughMix"};
const int kMetalKernelCount = 7;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GlowFxArgs a = Decode(rec);
    return aegl::RunThroughGpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::GpuCtx& sub) -> PF_Err {
                                   return aegl::RunGlowFxGpu(sub, a);
                               });
}

}  // namespace fx_through_hifi_glow
