// T1-03 MRD Chroma Blur — GPU dispatch (shared per-channel blur kernels, two passes).
#include "render.h"

#include "aegl/chanblur_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_blur_chroma {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdChanBlurH", "MrdChanBlurV"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunChanBlurGpu(ctx, Decode(rec));
}

}  // namespace fx_blur_chroma
