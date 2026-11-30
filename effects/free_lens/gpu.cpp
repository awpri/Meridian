// T2-18 MRD Flare Designer — GPU dispatch (MrdFreeLens).
#include "render.h"

#include "aegl/freelens_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_free_lens {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdFreeLens"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunFreeLensGpu(ctx, Decode(rec));
}

}  // namespace fx_free_lens
