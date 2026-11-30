// T6-18 MRD Flicker — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_flicker {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_flicker_gen;
    return rec.v[kParam_Amount] != 0.0 || rec.v[kParam_ColorFlicker] != 0.0;
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_flicker_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    // Smooth 1-D noise in [-1, 1] at `rate` knots per second (smoothstep between
    // hashed knots) and a sine wave; channel gains feed the matrix op's diagonal.
    const double rate = std::max(rec.v[kParam_Rate], 0.0);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    auto noise1 = [&](uint32_t salt) {
        const double x = rec.time_sec * rate;
        const double f = std::floor(x);
        const double t = x - f;
        const double s = t * t * (3.0 - 2.0 * t);
        const uint32_t k = (uint32_t)(int32_t)f;
        const double a0 = mrd::Hash01(k, seed, salt), a1 = mrd::Hash01(k + 1u, seed, salt);
        return 2.0 * (a0 + (a1 - a0) * s) - 1.0;
    };
    const double wave = std::sin(6.283185307179586 * rate * rec.time_sec +
                                 rec.v[kParam_WavePhase] * 0.017453292519943295);
    const int pat = (int)rec.v[kParam_Pattern];
    const double f = pat == 1 ? noise1(0x68E31DA4u) : (pat == 2 ? wave : 0.5 * (noise1(0x68E31DA4u) + wave));
    const double g = std::max(0.0, 1.0 + rec.v[kParam_Amount] / 100.0 * f);
    const double cf = rec.v[kParam_ColorFlicker] / 100.0;
    a.op = mrd::kOpMatrix;
    a.p[0] = (float)(g * (1.0 + cf * noise1(0x2C1B3C6Du)));
    a.p[5] = (float)(g * (1.0 + cf * noise1(0x297A2D39u)));
    a.p[10] = (float)(g * (1.0 + cf * noise1(0x5851F42Du)));
    a.p[12] = 1.f;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // clip_output_to_input
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_flicker
