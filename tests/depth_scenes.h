// Synthetic ground-truth scenes + metrics for the depth engine's tests
// (tests/mrdtest.cpp, tests/smoke_depth_estimate.mm, the benchmark).
//
// A pinhole camera at height cam_h looks along +Z over a textured ground plane
// that recedes to a horizon, under a sky, with a few fronto-parallel textured
// billboards ("boxes") standing on the ground at known distances. Everything is
// ray-cast per sub-sample, so the per-pixel depth is exact. The scene obeys the
// physics the estimator's cues assume — texture detail fades with the pixel's
// footprint (texture gradient / lost sharpness), distance haze (atmospheric
// perspective), and a translating camera produces parallax ∝ 1 / Z — so the
// scenes measure whether the estimator uses those cues correctly; they cannot
// measure how it does on footage that violates them (docs/DEPTH_ENGINE.md).
// Variants switch the cues off one by one.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

#include "mrd/image.h"
#include "mrd/noise.h"

namespace depthscene {

struct Box {
    float z, x0, x1, h;       // billboard at depth z spanning world X [x0, x1] and height [0, h]
    float r, g, b;            // base color
};

struct Spec {
    int W = 480, H = 270;
    float f = 0.f;            // focal length px (0: 0.9 W)
    float horizon = 0.40f;    // horizon row / H
    float cam_h = 1.6f;
    float beta = 0.010f;      // haze extinction (1 / m); 0 = clear air
    bool lod = true;          // texture detail fades with the pixel footprint
    bool sky = true;
    std::vector<Box> boxes;
};

inline Spec DefaultSpec(int W = 480, int H = 270) {
    Spec s;
    s.W = W;
    s.H = H;
    s.f = 0.9f * (float)W;
    s.boxes = {{5.f, -1.6f, -0.2f, 1.4f, 0.75f, 0.35f, 0.25f},
               {9.f, 0.6f, 2.4f, 2.2f, 0.30f, 0.45f, 0.70f},
               {16.f, -3.0f, -1.0f, 2.8f, 0.80f, 0.70f, 0.30f}};
    return s;
}

struct Frame {
    int W = 0, H = 0;
    std::vector<float> rgb;   // 3 per pixel
    std::vector<float> z;     // per pixel z-depth (m); 1e4 = sky
};

namespace detail {

inline float Fade(float footprint, float lambda, bool lod) {
    if (!lod) return 1.f;
    const float t = 1.f - 1.2f * footprint / lambda;
    return t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
}

inline float V(float x, float y, float cell, uint32_t salt) { return mrd::ValueNoise01(x, y, cell, salt); }

inline void Ground(float X, float Z, float fp, bool lod, float* c) {
    const float big = V(X, Z, 7.f, 11);
    const float base[3] = {0.28f + 0.18f * big, 0.40f + 0.16f * big, 0.20f + 0.08f * big};
    float d = 0.f;
    d += (V(X, Z, 0.9f, 21) - 0.5f) * 0.55f * Fade(fp, 0.9f, lod);
    d += (V(X, Z, 0.3f, 22) - 0.5f) * 0.45f * Fade(fp, 0.3f, lod);
    d += (V(X, Z, 0.1f, 23) - 0.5f) * 0.35f * Fade(fp, 0.1f, lod);
    d += (V(X, Z, 0.03f, 24) - 0.5f) * 0.35f * Fade(fp, 0.03f, lod);
    d += (V(X, Z, 0.012f, 25) - 0.5f) * 0.30f * Fade(fp, 0.012f, lod);
    const int cx = (int)std::floor(X / 1.5f), cz = (int)std::floor(Z / 1.5f);
    const float ck = (((cx + cz) & 1) ? 0.07f : -0.07f) * Fade(fp, 1.5f, lod);
    for (int i = 0; i < 3; ++i) c[i] = base[i] * (1.f + d) + ck;
}

inline void BoxTex(const Box& b, float X, float Y, float fp, bool lod, float* c) {
    float d = 0.f;
    d += (V(X, Y, 0.4f, 31) - 0.5f) * 0.5f * Fade(fp, 0.4f, lod);
    d += (V(X, Y, 0.12f, 32) - 0.5f) * 0.45f * Fade(fp, 0.12f, lod);
    d += (V(X, Y, 0.04f, 33) - 0.5f) * 0.3f * Fade(fp, 0.04f, lod);
    d += (V(X, Y, 0.015f, 34) - 0.5f) * 0.3f * Fade(fp, 0.015f, lod);
    const float st = (((int)std::floor(Y / 0.25f)) & 1) ? 0.10f : -0.10f;
    const float k = 1.f + d + st * Fade(fp, 0.25f, lod);
    c[0] = b.r * k;
    c[1] = b.g * k;
    c[2] = b.b * k;
}

inline void Sky(const Spec& s, float px, float py, float* c) {
    const float yh = s.horizon * (float)s.H;
    float t = (yh - py) / yh;
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    t = std::pow(t, 0.7f);
    const float cl = (V(px, py, 40.f, 5) - 0.5f) * 0.10f;
    c[0] = 0.86f + (0.38f - 0.86f) * t + cl;
    c[1] = 0.90f + (0.58f - 0.90f) * t + cl;
    c[2] = 0.97f + (0.95f - 0.97f) * t + cl * 0.5f;
}

}  // namespace detail

// Render the scene from a camera at world X = cam_x (noiseless, linear 0..1 floats).
inline void Render(const Spec& s, float cam_x, Frame* out) {
    using namespace detail;
    const int W = s.W, H = s.H;
    const float f = s.f > 0.f ? s.f : 0.9f * (float)W;
    const float yh = s.horizon * (float)H;
    out->W = W;
    out->H = H;
    out->rgb.assign((size_t)W * H * 3, 0.f);
    out->z.assign((size_t)W * H, 1e4f);
    const float fog[3] = {0.80f, 0.85f, 0.92f};
    constexpr int kSS = 2;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float acc[3] = {0.f, 0.f, 0.f};
            for (int sy = 0; sy < kSS; ++sy)
                for (int sx = 0; sx < kSS; ++sx) {
                    const float px = (float)x + ((float)sx + 0.5f) / kSS, py = (float)y + ((float)sy + 0.5f) / kSS;
                    const float dx = (px - 0.5f * (float)W) / f, dy = -(py - yh) / f;
                    float c[3];
                    float z = 1e4f;
                    bool hit = false;
                    // billboards (nearest wins)
                    float bz = 1e30f;
                    const Box* bb = nullptr;
                    for (const Box& b : s.boxes) {
                        const float X = cam_x + dx * b.z, Y = s.cam_h + dy * b.z;
                        if (X >= b.x0 && X <= b.x1 && Y >= 0.f && Y <= b.h && b.z < bz) {
                            bz = b.z;
                            bb = &b;
                        }
                    }
                    float gz = 1e30f;
                    if (dy < 0.f) gz = s.cam_h / (-dy);
                    if (bb && bz < gz) {
                        const float X = cam_x + dx * bz, Y = s.cam_h + dy * bz;
                        BoxTex(*bb, X, Y, bz / f, s.lod, c);
                        z = bz;
                        hit = true;
                    } else if (gz < 1e29f) {
                        const float X = cam_x + dx * gz;
                        const float fp = std::max(gz / f, gz * gz / (f * s.cam_h));
                        Ground(X, gz, fp, s.lod, c);
                        z = gz;
                        hit = true;
                    }
                    if (hit) {
                        const float T = std::exp(-s.beta * z);
                        for (int i = 0; i < 3; ++i) c[i] = fog[i] * (1.f - T) + c[i] * T;
                    } else if (s.sky) {
                        Sky(s, px, py, c);
                    } else {
                        c[0] = c[1] = c[2] = 0.5f;
                    }
                    if (sx == 0 && sy == 0) out->z[(size_t)y * W + x] = z;
                    for (int i = 0; i < 3; ++i) acc[i] += c[i];
                }
            // the centre sample's depth: use the (0,0) sub-sample's — re-evaluate at the pixel centre below
            for (int i = 0; i < 3; ++i) out->rgb[((size_t)y * W + x) * 3 + i] = acc[i] / (float)(kSS * kSS);
        }
    // Ground-truth depth at the pixel centre (the loop above stored the first sub-sample's).
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float px = (float)x + 0.5f, py = (float)y + 0.5f;
            const float dx = (px - 0.5f * (float)W) / f, dy = -(py - yh) / f;
            float z = 1e4f;
            float bz = 1e30f;
            for (const Box& b : s.boxes) {
                const float X = cam_x + dx * b.z, Y = s.cam_h + dy * b.z;
                if (X >= b.x0 && X <= b.x1 && Y >= 0.f && Y <= b.h && b.z < bz) bz = b.z;
            }
            const float gz = dy < 0.f ? s.cam_h / (-dy) : 1e30f;
            z = std::min(bz, gz);
            out->z[(size_t)y * W + x] = z < 1e29f ? z : 1e4f;
        }
}

// Thin-lens defocus about a focus distance: a gather over the circle of confusion
// r = k |1/Z - 1/focus| px (k px*m), each tap counting only if its own circle reaches the pixel.
inline void Defocus(Frame* f, float focus_z, float k) {
    const Frame src = *f;
    constexpr int kN = 40;
    for (int y = 0; y < f->H; ++y)
        for (int x = 0; x < f->W; ++x) {
            const float zc = src.z[(size_t)y * f->W + x];
            const float R = k * std::fabs(1.f / zc - 1.f / focus_z);
            if (R < 0.4f) continue;
            float acc[3] = {0.f, 0.f, 0.f};
            float ws = 0.f;
            for (int i = 0; i < kN; ++i) {
                const float t = ((float)i + 0.5f) / (float)kN;
                const float rho = R * std::sqrt(t), an = (float)i * 2.39996323f;
                int sx = (int)std::floor((float)x + 0.5f + rho * std::cos(an)), sy = (int)std::floor((float)y + 0.5f + rho * std::sin(an));
                sx = sx < 0 ? 0 : (sx > f->W - 1 ? f->W - 1 : sx);
                sy = sy < 0 ? 0 : (sy > f->H - 1 ? f->H - 1 : sy);
                const float zs = src.z[(size_t)sy * f->W + sx];
                const float Rs = k * std::fabs(1.f / zs - 1.f / focus_z);
                const float w = (Rs + 1.f >= rho) ? 1.f : 0.f;
                for (int c = 0; c < 3; ++c) acc[c] += w * src.rgb[((size_t)sy * f->W + sx) * 3 + c];
                ws += w;
            }
            if (ws > 0.f)
                for (int c = 0; c < 3; ++c) f->rgb[((size_t)y * f->W + x) * 3 + c] = acc[c] / ws;
        }
}

// Sensor noise (Gaussian-ish via triangular sum, deterministic), exposure flicker, 8-bit quantization.
inline std::vector<mrd::Px8> ToPx8(const Frame& fr, float sigma, uint32_t salt, float gain) {
    std::vector<mrd::Px8> o((size_t)fr.W * fr.H);
    for (int y = 0; y < fr.H; ++y)
        for (int x = 0; x < fr.W; ++x) {
            uint8_t ch[3];
            for (int i = 0; i < 3; ++i) {
                float v = fr.rgb[((size_t)y * fr.W + x) * 3 + i] * gain;
                v += sigma * 1.2f * mrd::TriNoise(x * 3 + i, y, salt);
                v = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
                ch[i] = (uint8_t)(v * 255.f + 0.5f);
            }
            o[(size_t)y * fr.W + x] = mrd::Px8{255, ch[0], ch[1], ch[2]};
        }
    return o;
}

// The same, as float ARGB pixels (no quantization): sensor noise + exposure gain, clamped to 0..1.
inline std::vector<mrd::PxF> ToPxF(const Frame& fr, float sigma, uint32_t salt, float gain) {
    std::vector<mrd::PxF> o((size_t)fr.W * fr.H);
    for (int y = 0; y < fr.H; ++y)
        for (int x = 0; x < fr.W; ++x) {
            float ch[3];
            for (int i = 0; i < 3; ++i) {
                float v = fr.rgb[((size_t)y * fr.W + x) * 3 + i] * gain;
                v += sigma * 1.2f * mrd::TriNoise(x * 3 + i, y, salt);
                ch[i] = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
            }
            o[(size_t)y * fr.W + x] = mrd::PxF{1.f, ch[0], ch[1], ch[2]};
        }
    return o;
}

// ---------------------------------------------------------------- metrics

// Spearman rank correlation (average ranks for ties) of two equally long sequences.
inline double Spearman(const std::vector<float>& a, const std::vector<float>& b) {
    const size_t n = a.size();
    auto ranks = [n](const std::vector<float>& v) {
        std::vector<size_t> idx(n);
        std::iota(idx.begin(), idx.end(), (size_t)0);
        std::sort(idx.begin(), idx.end(), [&](size_t p, size_t q) { return v[p] < v[q]; });
        std::vector<double> r(n);
        for (size_t i = 0; i < n;) {
            size_t j = i;
            while (j + 1 < n && v[idx[j + 1]] == v[idx[i]]) ++j;
            const double rk = 0.5 * (double)(i + j);
            for (size_t k = i; k <= j; ++k) r[idx[k]] = rk;
            i = j + 1;
        }
        return r;
    };
    const std::vector<double> ra = ranks(a), rb = ranks(b);
    double ma = 0, mb = 0;
    for (size_t i = 0; i < n; ++i) {
        ma += ra[i];
        mb += rb[i];
    }
    ma /= (double)n;
    mb /= (double)n;
    double sab = 0, saa = 0, sbb = 0;
    for (size_t i = 0; i < n; ++i) {
        sab += (ra[i] - ma) * (rb[i] - mb);
        saa += (ra[i] - ma) * (ra[i] - ma);
        sbb += (rb[i] - mb) * (rb[i] - mb);
    }
    return saa > 0 && sbb > 0 ? sab / std::sqrt(saa * sbb) : 0.0;
}

}  // namespace depthscene
