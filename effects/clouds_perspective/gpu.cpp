// T4-46 MRD Perspective Clouds — GPU dispatch (shared texture kernel).
#include "render.h"

#include "aegl/texture_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_clouds_perspective {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTexture"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureGpu(ctx, Decode(rec));
}

}  // namespace fx_clouds_perspective
