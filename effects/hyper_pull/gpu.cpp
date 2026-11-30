// T8-80 MRD Zoom Pull — GPU dispatch: the zoom burst per side into scratch
// worlds, then MrdThroughMix (aegl/through_effect.h).
#include "render.h"

#include "aegl/gather_effect.h"
#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_hyper_pull {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGather", "MrdThroughMix"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    int call = 0;  // RunThroughGpu runs the outgoing side first, then the incoming one
    return aegl::RunThroughGpu(ctx, Mix(rec), Envelope(rec) > 0.f, [&](const aegl::GpuCtx& sub) -> PF_Err {
        return aegl::RunGatherGpu(sub, Decode(rec, call++ == 0 ? 0 : 1));
    });
}

}  // namespace fx_hyper_pull
