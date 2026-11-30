// T4-29 MRD Chroma Spiral — GPU dispatch (shared texture kernel).
#include "render.h"

#include "aegl/texture_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_texture_chroma_spiral {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTexture"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureGpu(ctx, Decode(rec));
}

}  // namespace fx_texture_chroma_spiral
