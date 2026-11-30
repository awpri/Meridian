// T8-54 MRD Through Waves — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/warp_effect.h"

namespace fx_through_waves {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_waves_gen;
    const mrd::WavesWarpArgs a = Decode(rec);
    aegl::WarpBoundedPad(rec, a.amp[0] * 1.001f, a.amp[0] * 1.001f, rec.v[kParam_Edges], pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::WavesWarpArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunWarpCpu(sub, a, mrd::WavesWarpRender<mrd::Px8>,
                                                           mrd::WavesWarpRender<mrd::Px16>,
                                                           mrd::WavesWarpRender<mrd::PxF>);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_waves_gen;
    return rec.v[kParam_PhaseSpeed] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_waves_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::WavesWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_waves_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::WavesWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    a.count = 1;
    const bool longitudinal = (int)rec.v[kParam_WaveType] == 2;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    // Travel direction: 0 deg = down, 90 deg = right (line-wipe convention).
    const double d = rec.v[kParam_Direction] * 0.017453292519943295;
    a.dx[0] = (float)std::sin(d);
    a.dy[0] = (float)std::cos(d);
    a.nx[0] = longitudinal ? a.dx[0] : -a.dy[0];
    a.ny[0] = longitudinal ? a.dy[0] : a.dx[0];
    const double wl = rec.v[kParam_Wavelength] < 2.0 ? 2.0 : rec.v[kParam_Wavelength];
    a.k[0] = (float)(6.283185307179586 / wl);
    a.phase[0] = aegl::WarpRad(rec.v[kParam_Phase] + rec.v[kParam_PhaseTravel] * mix +
                               rec.v[kParam_PhaseSpeed] * rec.time_sec);
    a.amp[0] = (float)rec.v[kParam_PeakAmplitude] * ds * e;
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

}  // namespace fx_through_waves
