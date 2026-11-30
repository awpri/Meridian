// T8-45 MRD Through Datamosh — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_pixel_mosh {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_pixel_mosh_gen;
    const mrd::GatherArgs a = Decode(rec);
    const float v = std::sqrt(a.p[4] * a.p[4] + a.p[5] * a.p[5]) + a.p[6];
    const int d = (int)std::ceil(v * (1.f + a.p[9])) + 2;
    *pad_x = d;
    *pad_y = d;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunGatherCpu(sub, a);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_pixel_mosh_gen;
    return rec.v[kParam_GlitchRate] != 0.0 || rec.v[kParam_Evolve] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_pixel_mosh_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_pixel_mosh_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 41;
    const float ds = aegl::GatherScale(rec);
    const double rate = std::max(rec.v[kParam_GlitchRate], 0.0);
    const int32_t key = (int32_t)std::floor(rec.time_sec * rate);
    a.p[0] = std::max((float)rec.v[kParam_BlockSize], 2.f);
    a.p[1] = (float)(rec.v[kParam_PeakCorruption] / 100.0) * e;
    const double th = rec.v[kParam_FlowDirection] * 0.017453292519943295;
    a.p[4] = (float)(std::sin(th) * rec.v[kParam_Flow]) * ds * e;
    a.p[5] = (float)(std::cos(th) * rec.v[kParam_Flow]) * ds * e;
    a.p[6] = std::max((float)rec.v[kParam_Turbulence], 0.f) * ds * e;
    a.p[7] = std::max((float)rec.v[kParam_TurbulenceScale], 4.f);
    a.p[8] = (float)(rec.v[kParam_Smear] / 100.0);
    a.p[9] = std::min((float)(rec.v[kParam_ChromaSplit] / 100.0), 1.f);
    a.p[10] = (float)(rec.time_sec * rec.v[kParam_Evolve]);
    a.p[11] = 1.f;
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973) + (uint32_t)key * 7919u;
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

}  // namespace fx_through_pixel_mosh
