// T8-01 MRD Clock Wipe — GPU dispatch.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_wipe_clock {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdClockWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::ClockWipeArgs a = Decode(rec);
    mrd::MrdClockWipeValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.cx = a.cx;
    v.cy = a.cy;
    v.startRad = a.start_rad;
    return aegl::RunWipeGpu(ctx, "MrdClockWipe", b, &v, sizeof(v));
}

}  // namespace fx_wipe_clock
