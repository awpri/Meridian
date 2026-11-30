// T8-68 MRD Lightning To Edges — GPU dispatch (MrdZapFanPoints, then MrdZapFan).
#include "render.h"

#include "aegl/zapfan_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_zap_to {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdZapFanPoints", "MrdZapFan"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunZapFanGpu(ctx, Decode(rec));
}

}  // namespace fx_zap_to
