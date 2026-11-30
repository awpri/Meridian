// T5-03 MRD Chroma Clamp — GPU dispatch (shared color-op kernel).
#include "render.h"

#include "aegl/colorop_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_chroma_clamp {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdColorOp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpGpu(ctx, Decode(rec));
}

}  // namespace fx_chroma_clamp
