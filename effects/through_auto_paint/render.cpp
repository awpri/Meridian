// T8-77 MRD Through Auto Paint — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the auto-paint op on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "aegl/through_effect.h"
#include "effect_gen.h"

namespace fx_through_auto_paint {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const int d = (int)std::ceil(2.5f * a.p[0] + a.p[22]) + 3;
    *pad_x = d;
    *pad_y = d;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err { return aegl::RunGatherCpu(sub, a); });
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_auto_paint_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_auto_paint_gen;
    const float e = mrd::ThroughEnvelope(Mix(rec));
    // Strokes broaden toward the midpoint (a few big strokes of color); the
    // painted look arrives early (Mix 1.5 e) so the dissolve runs painting to painting.
    const float grow = 0.3f + 0.7f * e;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 38;
    const float ds = aegl::GatherScale(rec);
    const float G = std::max((float)rec.v[kParam_PeakBrushSize] * grow * ds, 2.f);
    a.p[0] = G;
    a.p[1] = std::min(std::max((float)rec.v[kParam_StrokeLength] * grow * ds, 1.f), 2.f * G);
    a.p[2] = std::min(std::max((float)rec.v[kParam_StrokeWidth] * grow * ds, 1.f), G);
    a.p[3] = (float)(rec.v[kParam_Jitter] / 100.0);
    a.i[1] = std::min(std::max((int)rec.v[kParam_Direction] - 1, 0), 2);
    a.p[5] = (float)(rec.v[kParam_Angle] * 0.017453292519943295);
    a.p[6] = (float)(rec.v[kParam_AngleVariation] * 0.017453292519943295);
    const double det = rec.v[kParam_Detail] / 100.0 * (1.0 - e);  // the fine layer fades out mid-transition
    a.p[7] = det > 0.0 ? (float)(0.02 + (1.0 - det) * 0.3) : 0.f;
    a.p[8] = (float)(rec.v[kParam_Bristles] / 100.0);
    a.p[9] = std::max((float)rec.v[kParam_BristleDensity], 0.5f);
    a.p[10] = (float)(rec.v[kParam_ColorVariation] / 100.0);
    a.p[21] = std::min(1.5f * e, 1.f);
    a.p[22] = std::max(0.25f * G, 1.f);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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

}  // namespace fx_through_auto_paint
