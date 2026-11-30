// T8-34 MRD Through Distort — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/warp_effect.h"

namespace fx_through_distort {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_distort_gen;
    const mrd::BubbleWarpArgs a = Decode(rec);
    aegl::WarpBoundedPad(rec, a.amp[0] * rec.dsx, a.amp[0] * rec.dsy, rec.v[kParam_Edges], pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::BubbleWarpArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunWarpCpu(sub, a, mrd::BubbleWarpRender<mrd::Px8>,
                                                           mrd::BubbleWarpRender<mrd::Px16>,
                                                           mrd::BubbleWarpRender<mrd::PxF>);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_distort_gen;
    return rec.v[kParam_ShiftSpeedX] != 0.0 || rec.v[kParam_ShiftSpeedY] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_distort_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::BubbleWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_distort_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::BubbleWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.dsx = rec.dsx > 0.f ? rec.dsx : 1.f;
    a.dsy = rec.dsy > 0.f ? rec.dsy : 1.f;
    a.inv_dsx = 1.f / a.dsx;
    a.inv_dsy = 1.f / a.dsy;
    a.count = 1;
    a.amp[0] = (float)rec.v[kParam_PeakAmplitude] * e;
    a.cell[0] = (float)(rec.v[kParam_Size] < 4.0 ? 4.0 : rec.v[kParam_Size]);
    a.octaves[0] = (int)std::floor(rec.v[kParam_Detail] + 0.5);
    a.octaves[0] = a.octaves[0] < 1 ? 1 : (a.octaves[0] > 6 ? 6 : a.octaves[0]);
    a.shx[0] = (float)(rec.v[kParam_ShiftSpeedX] * rec.time_sec + rec.v[kParam_DriftX] * mix);
    a.shy[0] = (float)(rec.v[kParam_ShiftSpeedY] * rec.time_sec + rec.v[kParam_DriftY] * mix);
    a.salt[0] = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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

}  // namespace fx_through_distort
