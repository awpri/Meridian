// T8-53 MRD Through Vortex — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/warp_effect.h"

namespace fx_through_vortex {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_vortex_gen;
    const mrd::VortexWarpArgs a = Decode(rec);
    (void)a;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::VortexWarpArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunWarpCpu(sub, a, mrd::VortexWarpRender<mrd::Px8>,
                                                           mrd::VortexWarpRender<mrd::Px16>,
                                                           mrd::VortexWarpRender<mrd::PxF>);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_vortex_gen;
    return rec.v[kParam_TwistSpeed] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_vortex_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::VortexWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_vortex_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::VortexWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    const double r = rec.v[kParam_Radius] * 0.5 * (rec.dsx + rec.dsy);
    a.inv_radius = r > 1e-3 ? (float)(1.0 / r) : 1000.f;
    a.twist = aegl::WarpRad((rec.v[kParam_PeakTwist] + rec.v[kParam_TwistSpeed] * rec.time_sec) * e);
    a.offset = aegl::WarpRad(rec.v[kParam_PeakSpin] * e);
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // clipping would drop the B side
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_through_vortex
