// T8-37 MRD Through Flashbulbs — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_flashbulbs {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_flashbulbs_gen;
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

bool TimeVarying(const aegl::Recipe&) { return true; }

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_flashbulbs_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_flashbulbs_gen;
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
    a.op = 22;
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    const double rate = std::max(rec.v[kParam_Rate], 0.01);
    const double dur = std::max(rec.v[kParam_Duration], 0.001);
    const float diag = std::sqrt(lw * lw + lh * lh);
    const int64_t jn = (int64_t)std::floor(rec.time_sec * rate);
    int n = 0;
    float live = 0.f;
    for (int64_t j = jn; j > jn - 64 && n < 6; --j) {
        const uint32_t uj = (uint32_t)j;
        if (mrd::Hash01(uj, seed, 0x3C6EF372u) >= 0.85f) continue;
        const double age = rec.time_sec - ((double)j + mrd::Hash01(uj, seed, 0x2C1B3C6Du)) / rate;
        if (age < 0.0) continue;
        const float sv = (float)std::exp(-age / dur);
        if (sv < 1e-3f) break;  // older slots are older still
        a.p[4 * n] = mrd::Hash01(uj, seed, 0x297A2D39u) * lw;
        a.p[4 * n + 1] = mrd::Hash01(uj, seed, 0x5851F42Du) * lh;
        a.p[4 * n + 2] = std::max((float)(rec.v[kParam_Size] / 100.0) * diag * (0.6f + 0.8f * mrd::Hash01(uj, seed, 0x68E31DA4u)), 0.5f);
        a.p[4 * n + 3] = (float)(rec.v[kParam_PeakStrength] / 100.0) * e * sv;
        live += sv;
        ++n;
    }
    a.i[0] = n;
    a.p[24] = (float)(rec.v[kParam_Pop] / 100.0) * e * std::min(live, 4.f);
    a.p[25] = rec.col[kParam_Color][0];
    a.p[26] = rec.col[kParam_Color][1];
    a.p[27] = rec.col[kParam_Color][2];
    a.p[28] = (float)(rec.v[kParam_Core] / 100.0);
    a.p[29] = 0.f;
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

}  // namespace fx_through_flashbulbs
