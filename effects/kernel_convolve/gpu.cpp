// T1-15 MRD Kernel Convolve — GPU dispatch (MrdConvolvePrep + MrdConvolve).
#include "render.h"

#include "aegl/convolve_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_kernel_convolve {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdConvolvePrep", "MrdConvolve"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunConvolveGpu(ctx, Decode(rec));
}

}  // namespace fx_kernel_convolve
