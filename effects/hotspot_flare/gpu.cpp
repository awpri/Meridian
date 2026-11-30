// T2-17 MRD Hotspot Flare — GPU dispatch (MrdHotspot(s), then MrdGatherTracked(Multi)).
#include "render.h"

#include "aegl/hotspot_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_hotspot_flare {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdHotspot", "MrdGatherTracked", "MrdHotspots",
                                          "MrdGatherTrackedMulti"};
const int kMetalKernelCount = 4;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTrackedGatherGpu(ctx, Decode(rec), DecodeTrack(rec));
}

}  // namespace fx_hotspot_flare
