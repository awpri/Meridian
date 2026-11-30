// T6-20 MRD Flicker Match Color — GPU dispatch (MrdTimeGrid per image, MrdTimeGainApply).
#include "render.h"

#include "aegl/time_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_flicker_match_color {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTimeGrid", "MrdTimeGainApply"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeGainGpu(ctx, Decode(rec));
}

}  // namespace fx_flicker_match_color
