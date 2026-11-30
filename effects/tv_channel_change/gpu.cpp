// T8-74 MRD Channel Surf — GPU dispatch: the TV damage op per side into scratch worlds,
// then MrdThroughMix (aegl/through_effect.h).
#include "render.h"

#include "aegl/gather_effect.h"
#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_tv_channel_change {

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

}  // namespace fx_tv_channel_change
