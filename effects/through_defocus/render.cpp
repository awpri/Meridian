// T8-31 MRD Through Defocus — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "mrd/noise.h"

namespace fx_through_defocus {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_defocus_gen;
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = a.i[0] + 1;
    *pad_y = a.i[0] + 1;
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
    const float p = (float)rec.v[fx_through_defocus_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_defocus_gen;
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
    aegl::FillGatherPlacement(a, rec, true);
    a.op = 7;
    const float sc = aegl::GatherScale(rec);
    const float cap = (float)(mrd::kGatherMaxDefocusRadius - 1);
    const float r = std::min(std::max((float)rec.v[kParam_PeakRadius] * e * sc, 0.f), cap);
    for (int c = 0; c < 4; ++c) a.p[c] = r;
    a.i[0] = std::min((int)std::ceil(r) + 1, mrd::kGatherMaxDefocusRadius);
    const int pts = (int)std::floor(rec.v[kParam_IrisPoints] + 0.5);
    a.i[1] = pts < 3 ? 0 : std::min(pts, 12);
    a.p[4] = (float)(rec.v[kParam_IrisRotation] * 0.017453292519943295);
    a.p[5] = (float)(rec.v[kParam_Roundness] / 100.0);
    a.p[6] = (float)std::max(rec.v[kParam_Gamma], 0.1);
    a.p[7] = (float)std::pow(rec.v[kParam_HighlightThreshold] / 100.0, (double)a.p[6]);
    a.p[8] = (float)(rec.v[kParam_HighlightBoost] / 100.0);
    a.p[12] = lw * 0.5f;
    a.p[13] = lh * 0.5f;
    a.p[14] = 2.f / std::max(std::sqrt(lw * lw + lh * lh), 1.f);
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

}  // namespace fx_through_defocus
