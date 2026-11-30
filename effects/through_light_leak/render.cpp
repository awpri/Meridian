// T8-43 MRD Through Light Leak — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_light_leak {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_light_leak_gen;
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunGatherCpu(sub, a);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_light_leak_gen;
    return rec.v[kParam_Speed] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_light_leak_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_light_leak_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 21;
    const double kTau = 6.283185307179586;
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    const double te = rec.time_sec * rec.v[kParam_Speed];
    const int nb = std::min(std::max((int)(rec.v[kParam_Leaks] + 0.5), 1), 4);
    const float rad = (float)(rec.v[kParam_Size] / 100.0) * 0.5f * std::sqrt(lw * lw + lh * lh);
    const float st = std::sqrt(std::max((float)rec.v[kParam_Stretch], 0.01f));
    a.i[0] = nb;
    for (int k = 0; k < nb; ++k) {
        const uint32_t uk = (uint32_t)k;
        const float h1 = mrd::Hash01(uk, 2u, seed);
        const int side = std::min((int)(mrd::Hash01(uk, 1u, seed) * 4.f), 3);
        const float ax = side == 0 ? 0.f : (side == 1 ? 1.f : h1);
        const float ay = side == 2 ? 0.f : (side == 3 ? 1.f : h1);
        const double f1 = 0.07 + 0.12 * mrd::Hash01(uk, 3u, seed), f2 = 0.05 + 0.12 * mrd::Hash01(uk, 4u, seed);
        const double wx = 0.22 * std::sin(kTau * (f1 * te + mrd::Hash01(uk, 5u, seed)));
        const double wy = 0.22 * std::sin(kTau * (f2 * te + mrd::Hash01(uk, 6u, seed)));
        const double br = 0.85 + 0.15 * std::sin(kTau * (0.11 * te + mrd::Hash01(uk, 7u, seed)));
        const float r = std::max(rad * (0.6f + 0.8f * mrd::Hash01(uk, 8u, seed)) * (float)br, 0.5f);
        a.p[4 * k] = (float)((ax + wx) * lw);
        a.p[4 * k + 1] = (float)((ay + wy) * lh);
        a.p[4 * k + 2] = std::max(r * st, 0.5f);
        a.p[4 * k + 3] = std::max(r / st, 0.5f);
    }
    a.p[16] = rec.col[kParam_ColorA][0];
    a.p[17] = rec.col[kParam_ColorA][1];
    a.p[18] = rec.col[kParam_ColorA][2];
    a.p[19] = rec.col[kParam_ColorB][0];
    a.p[20] = rec.col[kParam_ColorB][1];
    a.p[21] = rec.col[kParam_ColorB][2];
    a.p[22] = (float)(rec.v[kParam_PeakIntensity] / 100.0) * e;
    a.p[23] = (int)rec.v[kParam_Blend] == 1 ? 1.f : 0.f;
    a.p[24] = std::min(std::max((float)(rec.v[kParam_Organic] / 100.0), 0.f), 1.f);
    a.p[25] = std::max((float)rec.v[kParam_OrganicSize], 4.f);
    a.p[26] = (float)(te * 90.0);
    a.p[27] = (float)(te * 37.0);
    a.salt = seed;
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

}  // namespace fx_through_light_leak
