// T8-44 MRD Luma Dissolve — GPU dispatch (one kernel).
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"

namespace fx_luma_dissolve {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdLumaDissolve"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::LumaDissolveArgs a = Decode(rec);
    mrd::MrdLumaDissolveValues v;
    const PF_EffectWorld* b = aegl::FillWipePrefix(v.p, ctx, a.c);
    v.source = a.source;
    return aegl::RunWipeGpu(ctx, "MrdLumaDissolve", b, &v, sizeof(v));
}

}  // namespace fx_luma_dissolve
