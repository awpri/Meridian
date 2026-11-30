// T8-46 MRD Through Pixel Sort — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"

namespace fx_through_pixel_sort {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_pixel_sort_gen;
    const mrd::GatherArgs a = Decode(rec);
    const int m = a.i[3] < 2 ? 2 : (a.i[3] > 64 ? 64 : a.i[3]);
    *pad_x = a.i[0] == 1 ? 0 : m;
    *pad_y = a.i[0] == 1 ? m : 0;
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
    const float p = (float)rec.v[fx_through_pixel_sort_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_pixel_sort_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 37;
    const float lo = (float)(rec.v[kParam_ThresholdLow] / 100.0), hi = (float)(rec.v[kParam_ThresholdHigh] / 100.0);
    a.i[0] = (int)rec.v[kParam_Direction] == 2 ? 1 : 0;
    a.i[1] = std::min(std::max((int)rec.v[kParam_SortBy] - 1, 0), 3);
    a.i[2] = (int)rec.v[kParam_Order] == 2 ? 1 : 0;
    const float ds = aegl::GatherScale(rec);
    a.i[3] = std::min(std::max((int)std::lround(rec.v[kParam_PeakSpan] * e * ds), 2), 64);
    a.p[0] = hi - (hi - lo) * e;
    a.p[1] = hi;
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

}  // namespace fx_through_pixel_sort
