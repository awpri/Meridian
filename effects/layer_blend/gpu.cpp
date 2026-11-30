// T9-09 MRD Layer — GPU dispatch (MrdBlend).
#include "render.h"

#include "aegl/blend_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_layer_blend {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdBlend"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunBlendGpu(ctx, Decode(rec));
}

}  // namespace fx_layer_blend
