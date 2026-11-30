// T6-08 MRD VHS Damage — decode + pad + CPU render (gather engine, op 11).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_vhs_damage {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const float reach = std::fabs(a.p[0]) * (1.f + 4.f * a.p[4]) + std::fabs(a.p[6]) + std::fabs(a.p[7]) + a.p[8];
    *pad_x = (int)std::ceil(reach) + 2;
    *pad_y = 2;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_vhs_damage_gen::kParam_RepeatEdgePixels] != 0.0;
}

bool TimeVarying(const aegl::Recipe&) { return true; }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_vhs_damage_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 11;
    // Per-frame randomness: 240 Hz time buckets are distinct at 24..120 fps.
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    const float sc = aegl::GatherScale(rec);
    float lw = (float)rec.ref_width, lh = (float)rec.ref_height;  // full-res layer
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left) * a.inv_dsx;
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top) * a.inv_dsy;
    }
    (void)lw;
    (void)lh;
    (void)sc;
    (void)fkey;
    a.salt = seed + (uint32_t)fkey * 7919u;
    a.p[0] = (float)rec.v[kParam_Tracking] * rec.dsx;
    a.p[1] = (float)std::max(rec.v[kParam_TrackingScale] * rec.dsy, 0.5);
    const double bv = rec.v[kParam_BandSpeed] * rec.time_sec;
    a.p[2] = (float)(bv - std::floor(bv));
    a.p[3] = (float)(rec.v[kParam_BandHeight] / 100.0);
    a.p[4] = (float)(rec.v[kParam_BandStrength] / 100.0);
    a.p[5] = (float)(rec.v[kParam_HeadSwitchHeight] / 100.0);
    a.p[6] = (float)rec.v[kParam_HeadSwitchSkew] * rec.dsx;
    a.p[7] = (float)rec.v[kParam_ChromaShift] * rec.dsx;
    a.p[8] = (float)rec.v[kParam_ChromaSmear] * rec.dsx;
    a.i[0] = std::min(std::max((int)std::ceil(a.p[8]), 1), 64);
    a.p[10] = (float)(rec.v[kParam_Snow] / 100.0);
    a.p[11] = (float)(rec.v[kParam_Saturation] / 100.0);
    a.p[12] = std::max(lh * rec.dsy, 1.f);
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
        Clip,  // Repeat Edge Pixels keeps the result on the layer
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_vhs_damage
