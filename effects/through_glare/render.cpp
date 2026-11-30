// T8-38 MRD Through Glare — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "aegl/warp_effect.h"

namespace fx_through_glare {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_glare_gen;
    const mrd::GatherArgs a = Decode(rec);
    const float reach = std::max((float)a.i[1] * a.p[0], a.i[2] > 0 ? a.p[11] * (1.f + a.p[13]) : 0.f);
    *pad_x = (int)std::ceil(reach) + 2;
    *pad_y = (int)std::ceil(reach) + 2;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunGatherCpu(sub, a);
                               });
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_glare_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_glare_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 9;
    // Streaks grow to Peak Length and back with the envelope.
    const float len = (float)rec.v[kParam_PeakLength] * aegl::GatherScale(rec) * e;
    const int m = std::min(std::max((int)std::ceil(2.f * len), 1), 2048);  // step <= 0.5 px
    a.p[0] = len / (float)m;
    a.i[1] = m;
    a.i[0] = std::min(std::max((int)(rec.v[kParam_Points] + 0.5), 2), 16);
    a.p[1] = (float)(rec.v[kParam_Rotation] * 0.017453292519943295);
    a.p[2] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.p[3] = (float)(rec.v[kParam_Knee] / 100.0);
    a.p[4] = (float)(rec.v[kParam_PeakIntensity] / 100.0) * e;
    a.p[5] = (float)std::max(rec.v[kParam_Taper], 0.1);
    a.p[6] = rec.col[kParam_Tint][0];
    a.p[7] = rec.col[kParam_Tint][1];
    a.p[8] = rec.col[kParam_Tint][2];
    a.i[3] = 1;
    const float hr = (float)rec.v[kParam_HaloRadius] * aegl::GatherScale(rec);
    a.p[11] = hr;
    a.p[12] = (float)(rec.v[kParam_HaloStrength] / 100.0);
    a.p[13] = (float)(rec.v[kParam_HaloDispersion] / 100.0);
    a.i[2] = hr > 0.5f && a.p[12] > 0.f ? std::min(std::max((int)std::ceil(6.2831853f * hr), 16), 2048) : 0;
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_through_glare
