// T6-17 MRD Three-Strip Color — GPU dispatch (shared color-op kernel).
#include "render.h"

#include "aegl/colorop_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_three_strip {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdColorOp"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpGpu(ctx, Decode(rec));
}

}  // namespace fx_three_strip
