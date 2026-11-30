// T8-67 MRD Lightning From Edges — GPU dispatch (MrdZapFanPoints, then MrdZapFan).
#include "render.h"

#include "aegl/zapfan_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_zap_from {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdZapFanPoints", "MrdZapFan"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunZapFanGpu(ctx, Decode(rec));
}

}  // namespace fx_zap_from
