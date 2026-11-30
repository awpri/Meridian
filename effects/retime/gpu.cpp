// T7-02 MRD Retime — GPU dispatch (the motion field passes when Motion Compensated, then MrdTimeInit, MrdTimeStep x frames, MrdTimeFinal).
#include "render.h"

#include "aegl/flow_effect.h"
#include "aegl/time_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_retime {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdTimeInit", "MrdTimeStep", "MrdTimeFinal", "MrdFlowDown", "MrdFlowCoarse", "MrdFlowRefine", "MrdFlowSmooth", "MrdFlowField"};
const int kMetalKernelCount = 8;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunFlowTimeGpu(ctx, Decode(rec), DecodeFlow(rec));
}

}  // namespace fx_retime
