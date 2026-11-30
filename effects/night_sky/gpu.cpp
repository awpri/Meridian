// T2-33 MRD Night Sky — GPU dispatch (MrdNightSky).
#include "render.h"

#include "aegl/nightsky_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_night_sky {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdNightSky"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunSkyGpu(ctx, Decode(rec));
}

}  // namespace fx_night_sky
