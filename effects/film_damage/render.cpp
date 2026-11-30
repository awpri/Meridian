// T6-03 MRD Film Damage — decode + pad + CPU render (gather engine, op 10).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_film_damage {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = (int)std::ceil(std::fabs(a.p[0])) + 2;
    *pad_y = (int)std::ceil(std::fabs(a.p[1])) + 2;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_film_damage_gen::kParam_RepeatEdgePixels] != 0.0;
}

bool TimeVarying(const aegl::Recipe&) { return true; }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_film_damage_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 10;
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
    const float sh = (float)rec.v[kParam_Shake];
    a.p[0] = (2.f * mrd::Hash01((uint32_t)fkey, seed, 0x68E31DA4u) - 1.f) * sh * rec.dsx;
    a.p[1] = (2.f * mrd::Hash01((uint32_t)fkey, seed, 0x2C1B3C6Du) - 1.f) * sh * rec.dsy;
    a.p[2] = 1.f + (2.f * mrd::Hash01((uint32_t)fkey, seed, 0x297A2D39u) - 1.f) * (float)(rec.v[kParam_Flicker] / 100.0);
    const int ns = std::min(std::max((int)(rec.v[kParam_ScratchCount] + 0.5), 0), 8);
    a.i[0] = ns;
    a.p[3] = (float)(rec.v[kParam_ScratchOpacity] / 100.0);
    a.p[4] = (float)rec.v[kParam_ScratchWidth];
    a.p[5] = (int)rec.v[kParam_ScratchColor] == 2 ? -1.f : 1.f;
    for (int k = 0; k < 8; ++k) {
        // Each scratch has a home column and wanders on smooth 0.3 Hz noise;
        // it shows in a frame with probability Scratch Presence.
        const uint32_t uk = (uint32_t)k;
        const double tt = rec.time_sec * 0.3 + (double)k * 7.13;
        const double f0 = std::floor(tt), ft = tt - f0, fs = ft * ft * (3.0 - 2.0 * ft);
        const double w0 = mrd::Hash01((uint32_t)(int32_t)f0, uk, seed ^ 0x5851F42Du);
        const double w1 = mrd::Hash01((uint32_t)(int32_t)f0 + 1u, uk, seed ^ 0x5851F42Du);
        const double wander = (2.0 * (w0 + (w1 - w0) * fs) - 1.0) * rec.v[kParam_ScratchWander];
        const bool shown = mrd::Hash01(uk, (uint32_t)fkey, seed ^ 0x3C6EF372u) < rec.v[kParam_ScratchPresence] / 100.0;
        a.p[6 + k] = shown ? (float)(mrd::Hash01(uk, seed, 0x1B873593u) * lw + wander) : -1e9f;
    }
    a.p[14] = (float)(rec.v[kParam_DustOpacity] / 100.0);
    a.p[15] = (float)std::max(rec.v[kParam_DustSize], 0.5);
    a.p[16] = (float)(rec.v[kParam_DustDensity] / 100.0);
    a.p[17] = (float)(rec.v[kParam_LightDust] / 100.0);
    a.i[1] = std::min(std::max((int)(rec.v[kParam_HairCount] + 0.5), 0), 4);
    a.p[18] = (float)(rec.v[kParam_HairOpacity] / 100.0);
    a.p[19] = (float)rec.v[kParam_HairWidth];
    a.p[24] = (float)rec.v[kParam_HairLength];
    a.p[20] = lw;
    a.p[21] = lh;
    a.p[22] = (float)(rec.v[kParam_StainOpacity] / 100.0);
    a.p[23] = (float)std::max(rec.v[kParam_StainSize], 10.0);
    a.i[2] = (int)(seed + (uint32_t)(int32_t)std::floor(rec.time_sec * 0.5) * 2654435761u);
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

}  // namespace fx_film_damage
