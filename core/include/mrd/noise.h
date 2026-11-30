// mrd_core: deterministic noise/hash library (INF-03).
// THE suite-wide RNG primitive. The same math is duplicated in kernel files
// (sync comments there) so CPU and every GPU backend produce BIT-IDENTICAL
// noise: 32-bit integer ops only — no trig, no 64-bit, no rand(), no
// platform-varying transcendentals (ARCHITECTURE §5 determinism rule).
// Grain, static, and all future procedural textures build on these.
#pragma once
#include <cmath>
#include <cstdint>

namespace mrd {

inline uint32_t Hash32(uint32_t x, uint32_t y, uint32_t salt) {
    uint32_t h = x * 0x8DA6B343u ^ y * 0xD8163841u ^ salt * 0xCB1AB31Fu;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

// Uniform in [0, 1).
inline float Hash01(uint32_t x, uint32_t y, uint32_t salt) {
    return (float)Hash32(x, y, salt) * (1.0f / 4294967296.0f);
}

// A seeded permutation of [0, n) by index, without a table (n <= 2^30): a
// 4-round Feistel network on the next even power of two, cycle-walked back
// into range — terminates, since x's own cycle returns to [0, n). Integer
// ops only; every index maps to a distinct one.
inline uint32_t ShuffleIndex(uint32_t x, uint32_t n, uint32_t seed) {
    int bits = 2;
    while (bits < 30 && (1u << bits) < n) bits += 2;
    const int half = bits / 2;
    const uint32_t mask = (1u << half) - 1u;
    uint32_t y = x;
    do {
        uint32_t l = y >> half, r = y & mask;
        for (uint32_t round = 0; round < 4; ++round) {
            const uint32_t t = l ^ (Hash32(r, round, seed) & mask);
            l = r;
            r = t;
        }
        y = (l << half) | r;
    } while (y >= n);
    return y;
}

// Zero-mean triangular noise in (-1, 1): sum of two uniforms. Bounded (no HDR
// spikes) and symmetric — the grain workhorse.
inline float TriNoise(int32_t x, int32_t y, uint32_t salt) {
    return Hash01((uint32_t)x, (uint32_t)y, salt) +
           Hash01((uint32_t)x, (uint32_t)y, salt ^ 0x9E3779B9u) - 1.f;
}

// Smooth value noise in [0,1): smoothstep-interpolated Hash01 lattice.
inline float ValueNoise01(float fx, float fy, float cell, uint32_t salt) {
    const float lx = fx / cell, ly = fy / cell;
    const float x0f = std::floor(lx), y0f = std::floor(ly);
    const int32_t x0 = (int32_t)x0f, y0 = (int32_t)y0f;
    float tx = lx - x0f, ty = ly - y0f;
    tx = tx * tx * (3.f - 2.f * tx);
    ty = ty * ty * (3.f - 2.f * ty);
    const float n00 = Hash01((uint32_t)x0, (uint32_t)y0, salt);
    const float n10 = Hash01((uint32_t)(x0 + 1), (uint32_t)y0, salt);
    const float n01 = Hash01((uint32_t)x0, (uint32_t)(y0 + 1), salt);
    const float n11 = Hash01((uint32_t)(x0 + 1), (uint32_t)(y0 + 1), salt);
    const float a = n00 + (n10 - n00) * tx;
    const float b = n01 + (n11 - n01) * tx;
    return a + (b - a) * ty;
}

// Fractal (FBM) value noise in ~[0,1]: `octaves` layers, lacunarity 2, gain 0.5.
inline float Fbm01(float fx, float fy, float cell, uint32_t salt, int octaves) {
    float sum = 0.f, amp = 1.f, norm = 0.f, c = cell;
    for (int i = 0; i < octaves; ++i) {
        sum += ValueNoise01(fx, fy, c, salt + (uint32_t)i * 0x9E3779B9u) * amp;
        norm += amp;
        amp *= 0.5f;
        c *= 0.5f;
    }
    return sum / norm;
}

// Worley/cellular: distances (in cell units) to the nearest (F1) and second-
// nearest (F2) jittered feature point of the 3x3 neighborhood.
// metric: 1 = Euclidean (round cells), 2 = Chebyshev (square), 3 = L1
// (diamond). Ternary abs/max only — the device mirror avoids fabs/fmax so no
// per-dialect guards are needed.
inline void Cellular2(float fx, float fy, float cell, uint32_t salt, float* f1, float* f2,
                      int metric = 1) {
    const float lx = fx / cell, ly = fy / cell;
    const int32_t x0 = (int32_t)std::floor(lx), y0 = (int32_t)std::floor(ly);
    float d1 = 1e9f, d2 = 1e9f;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            const int32_t cx = x0 + i, cy = y0 + j;
            const float jx = Hash01((uint32_t)cx, (uint32_t)cy, salt);
            const float jy = Hash01((uint32_t)cx, (uint32_t)cy, salt ^ 0x51ED2701u);
            const float dx = ((float)cx + jx) - lx;
            const float dy = ((float)cy + jy) - ly;
            const float ax = dx < 0.f ? -dx : dx;
            const float ay = dy < 0.f ? -dy : dy;
            const float d = metric == 2   ? (ax > ay ? ax : ay)
                            : metric == 3 ? ax + ay
                                          : std::sqrt(dx * dx + dy * dy);
            if (d < d1) {
                d2 = d1;
                d1 = d;
            } else if (d < d2) {
                d2 = d;
            }
        }
    *f1 = d1;
    *f2 = d2;
}

// Triangular value noise with a lattice cell size: cell <= 1 samples the
// integer grid directly (sharp per-pixel grain); larger cells bilinearly
// interpolate lattice samples (soft, bigger grain).
inline float ValueNoiseTri(float fx, float fy, float cell, uint32_t salt) {
    if (cell <= 1.001f) {
        return TriNoise((int32_t)std::floor(fx), (int32_t)std::floor(fy), salt);
    }
    const float lx = fx / cell, ly = fy / cell;
    const float x0f = std::floor(lx), y0f = std::floor(ly);
    const int32_t x0 = (int32_t)x0f, y0 = (int32_t)y0f;
    const float tx = lx - x0f, ty = ly - y0f;
    const float n00 = TriNoise(x0, y0, salt), n10 = TriNoise(x0 + 1, y0, salt);
    const float n01 = TriNoise(x0, y0 + 1, salt), n11 = TriNoise(x0 + 1, y0 + 1, salt);
    const float a = n00 + (n10 - n00) * tx;
    const float b = n01 + (n11 - n01) * tx;
    return a + (b - a) * ty;
}

}  // namespace mrd
