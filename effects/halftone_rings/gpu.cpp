// T4-15 MRD Halftone Rings — GPU dispatch (relief engine: H, V, composite).
#include "render.h"

#include "aegl/relief_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_halftone_rings {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdReliefH", "MrdReliefV", "MrdReliefComposite"};
const int kMetalKernelCount = 3;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefGpu(ctx, Decode(rec));
}

}  // namespace fx_halftone_rings
