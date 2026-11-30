// MRD Gradient Stops — GPU dispatch (MrdGradStops).
#include "render.h"

#include "aegl/gradstops_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_gradient_stops {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGradStops"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGradStopsGpu(ctx, Decode(rec));
}

}  // namespace fx_gradient_stops
