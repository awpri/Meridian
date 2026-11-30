// T8-71 MRD Parallax Strips Transition — GPU dispatch (MrdMotion).
#include "render.h"

#include "aegl/motion_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_parallax_strips_transition {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdMotion"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunMotionGpu(ctx, Decode(rec));
}

}  // namespace fx_parallax_strips_transition
