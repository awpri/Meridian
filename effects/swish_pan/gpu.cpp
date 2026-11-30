// T8-64 MRD Swish Pan — GPU dispatch (MrdMotion).
#include "render.h"

#include "aegl/motion_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_swish_pan {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdMotion"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunMotionGpu(ctx, Decode(rec));
}

}  // namespace fx_swish_pan
