// T8-36 MRD Through Film Look — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_film_look {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_film_look_gen;
    const mrd::GatherArgs a = Decode(rec);
    const int d = (a.p[4] > 0.f || a.p[5] > 0.f) ? (int)std::ceil(a.p[3]) + 2 : 0;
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
    using namespace fx_through_film_look_gen;
    return rec.v[kParam_Grain] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_film_look_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_film_look_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 35;
    float lwf = (float)rec.ref_width, lhf = (float)rec.ref_height;
    if (lwf < 1.f || lhf < 1.f) {
        lwf = (float)(rec.in_rect.right - rec.in_rect.left) / std::max(rec.dsx, 1e-3f);
        lhf = (float)(rec.in_rect.bottom - rec.in_rect.top) / std::max(rec.dsy, 1e-3f);
    }
    const float ds = aegl::GatherScale(rec);
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    a.p[0] = lwf;
    a.p[1] = lhf;
    a.p[3] = std::min(std::max((float)rec.v[kParam_SoftRadius], 0.f) * ds, 24.f);
    a.p[4] = (float)(rec.v[kParam_Softness] / 100.0);
    a.p[5] = (float)(rec.v[kParam_Halation] / 100.0);
    a.p[6] = (float)(rec.v[kParam_HalationThreshold] / 100.0);
    for (int c = 0; c < 3; ++c) {
        a.p[7 + c] = rec.col[kParam_HalationColor][c];
        a.p[20 + c] = rec.col[kParam_FadeColor][c];
    }
    a.p[10] = (float)std::pow(2.0, rec.v[kParam_Exposure] + rec.v[kParam_Flash] * e);
    a.p[11] = std::max((float)(rec.v[kParam_Contrast] / 100.0), 0.05f);
    a.p[12] = 0.4f;
    a.p[13] = (float)(rec.v[kParam_Toe] / 100.0);
    a.p[14] = std::max((float)(rec.v[kParam_Shoulder] / 100.0), 0.f);
    a.p[15] = (float)(rec.v[kParam_Saturation] / 100.0);
    const float tk = (float)(rec.v[kParam_Temperature] / 100.0), tm = (float)(rec.v[kParam_Tint] / 100.0);
    a.p[16] = 1.f + 0.12f * tk;
    a.p[17] = 1.f - 0.1f * tm;
    a.p[18] = 1.f - 0.12f * tk;
    a.p[19] = (float)(rec.v[kParam_Fade] / 100.0);
    a.p[23] = (float)(rec.v[kParam_Vignette] / 100.0);
    a.p[24] = (float)(rec.v[kParam_VignetteSize] / 100.0);
    a.p[25] = std::max((float)(rec.v[kParam_VignetteSoftness] / 100.0), 0.01f);
    a.p[26] = (float)(rec.v[kParam_Grain] / 100.0) * 0.5f;
    a.p[27] = std::max((float)rec.v[kParam_GrainSize], 0.5f);
    a.p[28] = (float)(rec.v[kParam_PeakStrength] / 100.0) * e;
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973) + (uint32_t)fkey * 7919u;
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

}  // namespace fx_through_film_look
