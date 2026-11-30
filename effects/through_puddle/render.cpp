// T8-48 MRD Through Puddle — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/warp_effect.h"

namespace fx_through_puddle {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_puddle_gen;
    const mrd::PuddleWarpArgs a = Decode(rec);
    aegl::WarpBoundedPad(rec, a.amp * rec.dsx, a.amp * rec.dsy, rec.v[kParam_Edges], pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::PuddleWarpArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunWarpCpu(sub, a, mrd::PuddleWarpRender<mrd::Px8>,
                                                           mrd::PuddleWarpRender<mrd::Px16>,
                                                           mrd::PuddleWarpRender<mrd::PxF>);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_puddle_gen;
    return rec.v[kParam_PhaseSpeed] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_puddle_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::PuddleWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_puddle_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::PuddleWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    a.dsx = rec.dsx > 0.f ? rec.dsx : 1.f;
    a.dsy = rec.dsy > 0.f ? rec.dsy : 1.f;
    a.inv_dsx = 1.f / a.dsx;
    a.inv_dsy = 1.f / a.dsy;
    a.amp = (float)rec.v[kParam_PeakAmplitude] * e;
    const double wl = rec.v[kParam_Wavelength] < 2.0 ? 2.0 : rec.v[kParam_Wavelength];
    a.k = (float)(6.283185307179586 / wl);
    a.phase = aegl::WarpRad(rec.v[kParam_Phase] + rec.v[kParam_PhaseTravel] * mix +
                            rec.v[kParam_PhaseSpeed] * rec.time_sec);
    a.r_in = (float)rec.v[kParam_InnerRadius];
    a.soft_in = (float)rec.v[kParam_InnerSoftness];
    a.r_out = (float)rec.v[kParam_OuterRadius];
    a.soft_out = (float)rec.v[kParam_OuterSoftness];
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

}  // namespace fx_through_puddle
