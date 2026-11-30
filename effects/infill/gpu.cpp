// T6-24 MRD Infill — GPU dispatch (the push-pull passes).
#include "render.h"

#include "aegl/infill_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_infill {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdInfillInit", "MrdInfillDown", "MrdInfillTop", "MrdInfillUp",
                                          "MrdInfillFinal"};
const int kMetalKernelCount = 5;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunInfillGpu(ctx, Decode(rec));
}

}  // namespace fx_infill
