// T8-33 MRD Through Digital Damage — GPU dispatch: the engine per side into scratch worlds,
// then MrdThroughMix (aegl/through_effect.h).
#include "render.h"

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_digital_damage {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGather", "MrdThroughMix"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughGpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::GpuCtx& sub) -> PF_Err {
                                   return aegl::RunGatherGpu(sub, a);
                               });
}

}  // namespace fx_through_digital_damage
