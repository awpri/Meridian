// T9-08 MRD Sparkles Color — GPU dispatch (shared gather kernel).
#include "render.h"

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_sparkles_color {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGather", "MrdSparklesMatte"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    if (ctx.src2) return aegl::RunSparklesMatteGpu(ctx, Decode(rec), MatteChannel(rec));
    return aegl::RunGatherGpu(ctx, Decode(rec));
}

}  // namespace fx_sparkles_color
