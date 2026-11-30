// T7-08 MRD Stabilize — GPU dispatch (MrdStabSig, MrdStabSad + MrdStabPick per frame, MrdStabFit, MrdStabApply).
#include "render.h"

#include "aegl/stab_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_stabilize {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdStabSig", "MrdStabSad", "MrdStabPick", "MrdStabFit", "MrdStabApply"};
const int kMetalKernelCount = 5;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunStabGpu(ctx, Decode(rec));
}

}  // namespace fx_stabilize
