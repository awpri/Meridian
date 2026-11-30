// T7-10 MRD Freeze Frame — GPU dispatch (MrdTimeInit, MrdTimeStep x frames, MrdTimeFinal).
#include "render.h"

#include "aegl/time_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_freeze_frame {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTimeInit", "MrdTimeStep", "MrdTimeFinal"};
const int kMetalKernelCount = 3;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeGpu(ctx, Decode(rec));
}

}  // namespace fx_freeze_frame
