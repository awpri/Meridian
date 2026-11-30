// T8-74 MRD Channel Surf — decode + pad + CPU render (the generic dissolve-through-X of
// aegl/through_effect.h on the TV damage op 12, with a cut instead of a dissolve: the
// outgoing picture fades to black in bad reception, the incoming one comes up through it).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "aegl/through_effect.h"
#include "effect_gen.h"

namespace fx_tv_channel_change {
namespace {

float Smooth(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    // Rolling wraps over the whole frame height.
    *pad_x = (int)std::ceil(std::fabs(a.p[2]) + std::fabs(a.p[5])) + 2;
    *pad_y = (int)std::ceil(a.p[1]) + 2;
}

bool TimeVarying(const aegl::Recipe&) { return true; }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err { return aegl::RunGatherCpu(sub, a); });
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const double p = rec.v[fx_tv_channel_change_gen::kParam_Progress];
    return p < 50.0 ? 0.f : 1.f;
}

float Envelope(const aegl::Recipe& rec) {
    float p = (float)rec.v[fx_tv_channel_change_gen::kParam_Progress] / 100.f;
    p = p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
    return 1.f - std::fabs(2.f * p - 1.f);
}

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_tv_channel_change_gen;
    const float e = Envelope(rec);
    const float d = Smooth(0.f, 0.7f, e);    // artifact strength
    const float k = Smooth(0.55f, 1.f, e);   // fade to black: only near the cut
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 12;
    // Per-frame randomness: 240 Hz time buckets are distinct at 24..120 fps.
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.salt = seed + (uint32_t)fkey * 7919u;
    float lh = (float)rec.ref_height;  // full-res layer
    if (lh < 1.f) lh = (float)(rec.in_rect.bottom - rec.in_rect.top) * a.inv_dsy;
    const float H = std::max(lh * rec.dsy, 1.f);
    a.p[1] = H;
    const double roll = (rec.v[kParam_Roll] / 100.0 * lh + rec.v[kParam_RollSpeed] * rec.time_sec) * d;
    a.p[0] = (float)(roll * rec.dsy);
    a.p[2] = (float)rec.v[kParam_SyncWobble] * rec.dsx * d;
    a.p[3] = 3.f;  // wobble cycles per frame
    const double wph = 2.0 * rec.time_sec;
    a.p[4] = (float)(wph - std::floor(wph));
    a.p[5] = (float)rec.v[kParam_RgbSplit] * rec.dsx * d;
    a.p[6] = (float)(rec.v[kParam_Bars] / 100.0) * d;
    a.p[7] = 3.f;  // bars
    const double bph = 0.7 * rec.time_sec;
    a.p[8] = (float)(bph - std::floor(bph));
    a.p[9] = (float)(rec.v[kParam_Snow] / 100.0) * d;
    a.p[10] = (float)(rec.v[kParam_Scanlines] / 100.0) * d;
    a.p[11] = 1.f - (float)(rec.v[kParam_ColorLoss] / 100.0) * d;
    a.p[12] = k;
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

}  // namespace fx_tv_channel_change
