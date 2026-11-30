// T2-13 MRD Light Rays — GPU dispatch (shared gather kernel).
#include "render.h"

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_light_rays {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGather"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherGpu(ctx, Decode(rec));
}

}  // namespace fx_light_rays
