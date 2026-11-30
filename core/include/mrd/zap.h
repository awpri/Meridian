// mrd_core: lightning-bolt primitives shared by the gather engine's Energy
// Zap (op 34) and the zap-fan engine (mrd/zapfan.h). Device mirrors:
// MrdGZNoise / MrdGZFbm / MrdGZapSeg in core/kernels/mrd_gather_device.h.
#pragma once
#include <cmath>
#include <cstdint>

#include "mrd/image.h"
#include "mrd/noise.h"

namespace mrd {

// Jagged 1-D noise in [-1, 1] for lightning: piecewise-linear between hashed
// knots (a polyline), cross-faded smoothly between integer time keys tau (the
// bolt wiggles, never pops). ZFbm: octaves at 2x frequency, gain, each
// wiggling (1 + o)x faster.
inline float ZNoise(float x, float tau, uint32_t salt) {
    const float xi = std::floor(x), f = x - xi;
    const float ti = std::floor(tau), g = tau - ti;
    const float gs = g * g * (3.f - 2.f * g);
    const uint32_t i0 = (uint32_t)(int32_t)xi, k0 = (uint32_t)(int32_t)ti;
    const float a0 = Hash01(i0, k0, salt), a1 = Hash01(i0 + 1u, k0, salt);
    const float b0 = Hash01(i0, k0 + 1u, salt), b1 = Hash01(i0 + 1u, k0 + 1u, salt);
    const float av = a0 + (a1 - a0) * f, bv = b0 + (b1 - b0) * f;
    return 2.f * (av + (bv - av) * gs) - 1.f;
}

inline float ZFbm(float x, float tau, uint32_t salt, int oct, float gain) {
    float s = 0.f, amp = 1.f, norm = 0.f, fx = x;
    for (int o = 0; o < oct; ++o) {
        s += amp * ZNoise(fx, tau * (1.f + (float)o), salt + (uint32_t)o * 0x85EBCA6Bu);
        norm += amp;
        amp *= gain;
        fx *= 2.f;
    }
    return s / norm;
}

// Distance (render px) from (px, py) to one displaced bolt segment — origin
// (ox, oy), unit direction (ux, uy), length L — whose lateral offset at arc s
// is amp x env x ZFbm(k0 + (g0 + s) / cell); g = (g0 + s) / gl is the bolt
// parameter, env = sqrt(4 g (1 - g)) (both ends pinned) or sqrt(g) (pin = 1:
// a branch pinned at its root). The lateral distance is slope-corrected.
// Returns {distance, g at the closest arc}; {1e30, 0} beyond `reach`.
struct ZD {
    float d, g;
};
inline ZD ZapSeg(float px, float py, float ox, float oy, float ux, float uy, float L, float g0, float gl,
                 float amp, float cell, float k0, float tau, uint32_t salt, int oct, float gain, int pin,
                 float reach) {
    const float rx = px - ox, ry = py - oy;
    const float s = rx * ux + ry * uy, q = rx * -uy + ry * ux;
    if (q > reach || q < -reach || s < -reach || s > L + reach) return ZD{1e30f, 0.f};
    const float sc = s < 0.f ? 0.f : (s > L ? L : s);
    const float g = (g0 + sc) / gl;
    float env = pin == 1 ? g : 4.f * g * (1.f - g);
    env = std::sqrt(env < 0.f ? 0.f : (env > 1.f ? 1.f : env));
    const float D = amp * env * ZFbm(k0 + (g0 + sc) / cell, tau, salt, oct, gain);
    const float g2 = (g0 + sc + 1.f) / gl;
    float env2 = pin == 1 ? g2 : 4.f * g2 * (1.f - g2);
    env2 = std::sqrt(env2 < 0.f ? 0.f : (env2 > 1.f ? 1.f : env2));
    const float D2 = amp * env2 * ZFbm(k0 + (g0 + sc + 1.f) / cell, tau, salt, oct, gain);
    const float sl = D2 - D;
    const float dl = std::fabs(q - D) / std::sqrt(1.f + sl * sl);
    const float dg = s < 0.f ? -s : (s > L ? s - L : 0.f);
    return ZD{std::sqrt(dl * dl + dg * dg), g};
}

// Light (premultiplied rgb) over a straight S (or alone): coverage = the
// brightest channel, clamped (mirrors the gather engine's GLightOver).
inline F4 ZapLightOver(const F4& S, float gr, float gg, float gb, bool only) {
    const F4 s = only ? F4{} : S;
    float ga = gr > gg ? gr : gg;
    ga = ga > gb ? ga : gb;
    ga = ga > 1.f ? 1.f : (ga < 0.f ? 0.f : ga);
    const float oa = s.a + ga * (1.f - s.a);
    const float inv = 1.f / (oa > 1e-6f ? oa : 1e-6f);
    return F4{(s.r * s.a + gr) * inv, (s.g * s.a + gg) * inv, (s.b * s.a + gb) * inv, oa};
}

}  // namespace mrd
