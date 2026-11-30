// T6-09 MRD TV Damage — decode + pad + CPU render (gather engine, op 12).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_tv_damage {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    // Rolling wraps over the whole frame height.
    *pad_x = (int)std::ceil(std::fabs(a.p[2]) + std::fabs(a.p[5])) + 2;
    *pad_y = (int)std::ceil(a.p[1]) + 2;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_tv_damage_gen::kParam_RepeatEdgePixels] != 0.0;
}

bool TimeVarying(const aegl::Recipe&) { return true; }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_tv_damage_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 12;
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
    const float H = std::max(lh * rec.dsy, 1.f);
    a.p[1] = H;
    a.p[0] = (float)((rec.v[kParam_RollOffset] / 100.0 * lh + rec.v[kParam_RollSpeed] * rec.time_sec) * rec.dsy);
    a.p[2] = (float)rec.v[kParam_SyncWobble] * rec.dsx;
    a.p[3] = (float)rec.v[kParam_WobbleCycles];
    // Phases wrapped to [0, 1): device sin loses precision on large arguments.
    const double wph = rec.v[kParam_WobbleSpeed] * rec.time_sec;
    a.p[4] = (float)(wph - std::floor(wph));
    a.p[5] = (float)rec.v[kParam_RgbSplit] * rec.dsx;
    a.p[6] = (float)(rec.v[kParam_Bars] / 100.0);
    a.p[7] = (float)rec.v[kParam_BarCount];
    const double bph = rec.v[kParam_BarSpeed] * rec.time_sec;
    a.p[8] = (float)(bph - std::floor(bph));
    a.p[9] = (float)(rec.v[kParam_Snow] / 100.0);
    a.p[10] = (float)(rec.v[kParam_Scanlines] / 100.0);
    a.p[11] = (float)(rec.v[kParam_Saturation] / 100.0);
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

}  // namespace fx_tv_damage
