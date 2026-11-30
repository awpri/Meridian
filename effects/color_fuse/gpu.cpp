// T5-04 MRD Look Blend — GPU dispatch (MrdLookFuse).
#include "render.h"

#include "aegl/look_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_color_fuse {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdLookFuse"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunLookGpu(ctx, Decode(rec));
}

}  // namespace fx_color_fuse
