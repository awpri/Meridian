// mrd_core: glow-family engine (mrd/glowfx.h). Device mirror:
// core/kernels/mrd_glowfx_device.h — same statements, same order.
#include "mrd/glowfx.h"

#include <vector>

#include "mrd/blur.h"
#include "mrd/gather.h"
#include "mrd/noise.h"

namespace mrd {
namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

template <class P>
inline F4 GxTap(const ConstView<P>& s, int ix, int iy) {
    if (ix < 0 || iy < 0 || ix >= s.w || iy >= s.h) return F4{};
    return Traits<P>::load(s.at(ix, iy));
}

inline float GxLuma(const F4& c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

// Premultiplied "over" of a glow (gp premultiplied rgb, ga coverage) onto S.
inline F4 GxOver(const F4& S, float gr, float gg, float gb, float ga) {
    const float oa = S.a + ga * (1.f - S.a);
    const float inv = 1.f / (oa > 1e-6f ? oa : 1e-6f);
    return F4{(S.r * S.a + gr) * inv, (S.g * S.a + gg) * inv, (S.b * S.a + gb) * inv, oa};
}

}  // namespace

template <class P>
F4 GlowExtractPixel(const ConstView<P>& src, const GlowFxArgs& a, int x, int y) {
    const float* e = a.e;
    const int sx = x + a.origin_x, sy = y + a.origin_y;
    const F4 s = GxTap(src, sx, sy);
    if (a.extract == kGxDarks) {
        const float L = GxLuma(s);
        const float d = e[0] > 0.f ? (e[0] - L > 0.f ? (e[0] - L) / e[0] : 0.f) * s.a : 0.f;
        return F4{d, d, d, d};
    }
    if (a.extract == kGxEdges) {
        float l[9];
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i) {
                const F4 t = GxTap(src, sx + i - 1, sy + j - 1);
                l[j * 3 + i] = GxLuma(t) * t.a;
            }
        const float gx = (l[2] + 2.f * l[5] + l[8]) - (l[0] + 2.f * l[3] + l[6]);
        const float gy = (l[6] + 2.f * l[7] + l[8]) - (l[0] + 2.f * l[1] + l[2]);
        const float mag = std::sqrt(gx * gx + gy * gy) * 0.25f;
        float m = (mag - e[0] > 0.f ? mag - e[0] : 0.f) * e[2];
        m = m > 1.f ? 1.f : m;
        return F4{e[3] * m, e[4] * m, e[5] * m, m};
    }
    if (a.extract == kGxMask) {
        const float m = GlowSmooth(e[0] - e[1], e[0] + e[1], GxLuma(s)) * s.a;
        const float cr = e[6] > 0.5f ? s.r : e[3];
        const float cg = e[6] > 0.5f ? s.g : e[4];
        const float cb = e[6] > 0.5f ? s.b : e[5];
        return F4{cr * m, cg * m, cb * m, m};
    }
    // Highlights.
    const float hr = GlowKnee(s.r, e[0], e[1]) * e[2] * e[3] * s.a;
    const float hg = GlowKnee(s.g, e[0], e[1]) * e[2] * e[4] * s.a;
    const float hb = GlowKnee(s.b, e[0], e[1]) * e[2] * e[5] * s.a;
    float cov = hr > hg ? hr : hg;
    cov = cov > hb ? cov : hb;
    cov = cov > 1.f ? 1.f : cov;
    return F4{hr, hg, hb, cov};
}

template <class P>
F4 GlowCompositePixel(const ConstView<P>& src, const GlowFxArgs& a, F4 G, int x, int y) {
    const float* c = a.c;
    if (a.composite == kGcBandPass) {
        const F4 S0 = GxTap(src, x + a.origin_x, y + a.origin_y);
        if (c[2] > 0.5f) {
            const float l = c[1] + c[0] * GxLuma(G);
            return F4{l, l, l, S0.a};
        }
        return F4{c[1] + c[0] * G.r, c[1] + c[0] * G.g, c[1] + c[0] * G.b, S0.a};
    }
    G.r = G.r > 0.f ? G.r : 0.f;
    G.g = G.g > 0.f ? G.g : 0.f;
    G.b = G.b > 0.f ? G.b : 0.f;
    G.a = G.a > 0.f ? G.a : 0.f;
    F4 S = GxTap(src, x + a.origin_x, y + a.origin_y);
    const float mloc = GlowSmooth(c[1] - c[2], c[1] + c[2], GxLuma(S)) * S.a;
    if (a.composite == kGcDarken) {
        float k = G.r * c[0];
        k = k > 1.f ? 1.f : k;
        const float oa = S.a + k * (1.f - S.a);
        const float inv = 1.f / (oa > 1e-6f ? oa : 1e-6f);
        const float f = S.a * (1.f - k) * inv;
        return F4{S.r * f, S.g * f, S.b * f, oa};
    }
    if (a.composite == kGcOrthicon) {
        float k = GxLuma(G) * c[0];
        k = (k > 1.f ? 1.f : k) * (1.f - mloc);
        return F4{S.r * (1.f - k), S.g * (1.f - k), S.b * (1.f - k), S.a};
    }
    if (c[9] > 0.5f) S = F4{};  // glow only
    float gr, gg, gb, ga;
    if (a.composite == kGcRainbow || a.composite == kGcAura) {
        const float v = G.a > 1.f ? 1.f : G.a;
        float amt, ph;
        if (a.composite == kGcRainbow) {
            amt = v * c[0] * (1.f - mloc);
            ph = v * c[3] + c[4];
        } else {
            const float t = v * c[3] + c[4];
            const float w = 0.5f + 0.5f * std::cos(kTwoPi * t);
            amt = std::pow(w, c[5]) * c[0] * GlowSmooth(0.f, 0.05f, v);
            ph = v * c[7] + c[4];
        }
        gr = (0.5f + 0.5f * std::cos(kTwoPi * ph)) * amt;
        gg = (0.5f + 0.5f * std::cos(kTwoPi * (ph + 0.33333333f))) * amt;
        gb = (0.5f + 0.5f * std::cos(kTwoPi * (ph + 0.66666667f))) * amt;
        ga = amt > 1.f ? 1.f : amt;
    } else {
        const float k = a.composite == kGcDist ? c[0] * (1.f - mloc) : c[0];
        gr = G.r * k;
        gg = G.g * k;
        gb = G.b * k;
        ga = G.a * k;
        ga = ga > 1.f ? 1.f : ga;
    }
    if (c[8] > 0.f) {
        const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
        const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
        const float n1 = ValueNoise01(fx + c[11], fy, c[6], a.salt);
        const float n2 = ValueNoise01(fx, fy - c[11], c[6] * 0.7f, a.salt ^ 0x68E31DA4u);
        float n = (n1 + n2 - 1.f) * c[8] + 0.5f;
        n = n < 0.f ? 0.f : (n > 1.f ? 1.f : n);
        gr = gr * n;
        gg = gg * n;
        gb = gb * n;
        ga = ga * n;
    }
    if (a.composite == kGcScreen) {
        const float sr = S.r * S.a, sg = S.g * S.a, sb = S.b * S.a;
        const float cr = sr > 1.f ? 1.f : sr, cg = sg > 1.f ? 1.f : sg, cb = sb > 1.f ? 1.f : sb;
        const float qr = gr > 1.f ? 1.f : gr, qg = gg > 1.f ? 1.f : gg, qb = gb > 1.f ? 1.f : gb;
        const float oa = S.a + ga * (1.f - S.a);
        const float inv = 1.f / (oa > 1e-6f ? oa : 1e-6f);
        return F4{(cr + qr - cr * qr) * inv, (cg + qg - cg * qg) * inv, (cb + qb - cb * qb) * inv, oa};
    }
    return GxOver(S, gr, gg, gb, ga);
}

template <class P>
float GlowDepthT(const ConstView<P>& src, const ConstView<P>& depth, const GlowFxArgs& a, int x, int y) {
    const F4 p = a.has_depth ? GxTap(depth, x + a.origin2_x, y + a.origin2_y)
                             : GxTap(src, x + a.origin_x, y + a.origin_y);
    float d = GxLuma(p) * p.a;
    d = d < 0.f ? 0.f : (d > 1.f ? 1.f : d);
    if (a.depth_invert) d = 1.f - d;
    const float span = a.zfar - a.znear;
    const float sp = span >= 0.f ? (span > 1e-4f ? span : 1e-4f) : (span < -1e-4f ? span : -1e-4f);
    const float t = (d - a.znear) / sp;
    return t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
}

void GlowSetScale(GlowFxArgs& a, int s, const float wx[4], const float wy[4], float g) {
    float minw = 1e30f;
    for (int c = 0; c < 4; ++c) {
        if (wx[c] > 0.f && wx[c] < minw) minw = wx[c];
        if (wy[c] > 0.f && wy[c] < minw) minw = wy[c];
    }
    int f = 1;
    while (f < 64 && minw < 1e29f && minw >= 32.f * (float)f) f *= 2;
    a.pf[s] = f;
    int rx = 0, ry = 0;
    for (int c = 0; c < 4; ++c) {
        float lx = wx[c], ly = wy[c];
        if (f > 1) {
            const float ff = (float)(f * f);
            lx = lx * lx > ff ? std::sqrt(lx * lx - ff) / (float)f : 0.f;
            ly = ly * ly > ff ? std::sqrt(ly * ly - ff) / (float)f : 0.f;
        }
        a.wx[s][c] = lx;
        a.wy[s][c] = ly;
        const int r1 = BlurSupportRadius(lx, (BlurFilter)a.filter);
        const int r2 = BlurSupportRadius(ly, (BlurFilter)a.filter);
        rx = r1 > rx ? r1 : rx;
        ry = r2 > ry ? r2 : ry;
    }
    // Reach cap (truncates the kernel's far tail; weights renormalize).
    const int cap = f > 1 ? kGlowMaxReach / f - 3 : kGlowMaxReach;
    rx = rx < cap ? rx : cap;
    ry = ry < cap ? ry : cap;
    a.rxs[s] = rx;
    a.rys[s] = ry;
    const int reach_x = f > 1 ? (rx + 3) * f : rx;
    const int reach_y = f > 1 ? (ry + 3) * f : ry;
    a.rx = reach_x > a.rx ? reach_x : a.rx;
    a.ry = reach_y > a.ry ? reach_y : a.ry;
    a.g[s] = g;
}

namespace {

// One 1-D pass's per-slot weights k(-r..r) and their sums, summed in tap
// order — the values the per-tap GatherBlurWeight calls would give (the
// device evaluates them per tap: same statements, same order).
struct GxKernel {
    int r = 0;
    std::vector<float> k[4];
    float sum[4] = {0.f, 0.f, 0.f, 0.f};
    GxKernel(int radius, const float* w, int filter) : r(radius) {
        for (int c = 0; c < 4; ++c) {
            k[c].resize((size_t)(2 * r + 1));
            for (int i = -r; i <= r; ++i) {
                const float v = GatherBlurWeight(i, w[c], filter);
                k[c][(size_t)(i + r)] = v;
                sum[c] += v;
            }
        }
    }
};

// Separable blur of one row / column set with per-slot widths (the chanblur
// H/V arithmetic). `tap(k)` returns the (transparent-edged) sample at offset k.
template <class TapFn>
inline F4 GxBlur1D(const GxKernel& kn, TapFn tap) {
    float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f;
    const float *k0 = kn.k[0].data(), *k1 = kn.k[1].data(), *k2 = kn.k[2].data(), *k3 = kn.k[3].data();
    for (int k = -kn.r; k <= kn.r; ++k) {
        const F4 v = tap(k);
        const int i = k + kn.r;
        s0 += k0[i] * v.r;
        s1 += k1[i] * v.g;
        s2 += k2[i] * v.b;
        s3 += k3[i] * v.a;
    }
    const float* w = kn.sum;
    return F4{w[0] > 0.f ? s0 / w[0] : 0.f, w[1] > 0.f ? s1 / w[1] : 0.f, w[2] > 0.f ? s2 / w[2] : 0.f,
              w[3] > 0.f ? s3 / w[3] : 0.f};
}

}  // namespace

template <class P>
void GlowFxRender(const ConstView<P>& src, const View<P>& dst, const GlowFxArgs& a) {
    GlowFxRender(src, ConstView<P>{}, dst, a);
}

template <class P>
void GlowFxRender(const ConstView<P>& src, const ConstView<P>& depth, const View<P>& dst, const GlowFxArgs& a) {
    const int ew = dst.w + 2 * a.rx, eh = dst.h + 2 * a.ry;
    std::vector<F4> E0((size_t)ew * eh), T((size_t)dst.w * eh), acc1((size_t)dst.w * dst.h), Es, E1, acc2;
    std::vector<float> Z;
    for (int j = 0; j < eh; ++j)
        for (int i = 0; i < ew; ++i) E0[(size_t)j * ew + i] = GlowExtractPixel(src, a, i - a.rx, j - a.ry);
    if (a.flash) {
        // The Back's extract where the Front does not cover it (MrdGlowFlashBack).
        GlowFxArgs ab = a;
        ab.origin_x = a.origin2_x;
        ab.origin_y = a.origin2_y;
        E1.resize((size_t)ew * eh);
        acc2.resize((size_t)dst.w * dst.h);
        for (int j = 0; j < eh; ++j)
            for (int i = 0; i < ew; ++i) {
                F4 e{};
                if (a.has_depth) {
                    e = GlowExtractPixel(depth, ab, i - a.rx, j - a.ry);
                    const float k = 1.f - GxTap(src, i - a.rx + a.origin_x, j - a.ry + a.origin_y).a;
                    e = F4{e.r * k, e.g * k, e.b * k, e.a * k};
                }
                E1[(size_t)j * ew + i] = e;
            }
    }
    const bool zs = a.zlayers >= 2;
    if (zs) {
        Z.resize((size_t)ew * eh);
        Es.resize((size_t)ew * eh);
        for (int j = 0; j < eh; ++j)
            for (int i = 0; i < ew; ++i) Z[(size_t)j * ew + i] = GlowDepthT(src, depth, a, i - a.rx, j - a.ry);
    }
    for (int s = 0; s < a.nscales; ++s) {
        const float* wx = a.wx[s];
        const float* wy = a.wy[s];
        if (zs) {
            // This scale's depth slice of E (MrdGlowZSlice).
            for (size_t k = 0; k < Es.size(); ++k) {
                const float h = GlowZHat(Z[k], a.zlayers, s);
                const F4& e = E0[k];
                Es[k] = F4{e.r * h, e.g * h, e.b * h, e.a * h};
            }
        }
        const std::vector<F4>& E = zs ? Es : (a.flash && s == 1 ? E1 : E0);
        std::vector<F4>& acc = a.flash && s == 1 ? acc2 : acc1;  // flash: scale 1 has its own
        const bool first = s == 0 || (a.flash && s == 1);
        if (a.pf[s] > 1) {
            // Pyramid path (see GlowSetScale): E -> EL (box f x f, layer-aligned
            // blocks) -> H (transparent, apron ryL) -> V -> bilinear up into acc.
            const int f = a.pf[s];
            const int ex0 = (int)a.layer_x0 - a.rx, ey0 = (int)a.layer_y0 - a.ry;
            const int bx0 = GlowFloorDiv(ex0, f), by0 = GlowFloorDiv(ey0, f);
            const int bw = GlowFloorDiv(ex0 + ew - 1, f) - bx0 + 1;
            const int bh = GlowFloorDiv(ey0 + eh - 1, f) - by0 + 1;
            const int ryl = a.rys[s];
            std::vector<F4> EL((size_t)bw * bh), TL((size_t)bw * (bh + 2 * ryl)), BL((size_t)bw * bh);
            const float inv = 1.f / (float)(f * f);
            for (int v = 0; v < bh; ++v)
                for (int u = 0; u < bw; ++u) {
                    float q0 = 0.f, q1 = 0.f, q2 = 0.f, q3 = 0.f;
                    for (int j = 0; j < f; ++j) {
                        const int ey = (by0 + v) * f + j - ey0;
                        for (int i = 0; i < f; ++i) {
                            const int ex = (bx0 + u) * f + i - ex0;
                            if (ex < 0 || ey < 0 || ex >= ew || ey >= eh) continue;
                            const F4& t = E[(size_t)ey * ew + ex];
                            q0 += t.r;
                            q1 += t.g;
                            q2 += t.b;
                            q3 += t.a;
                        }
                    }
                    EL[(size_t)v * bw + u] = F4{q0 * inv, q1 * inv, q2 * inv, q3 * inv};
                }
            const GxKernel khl(a.rxs[s], wx, a.filter), kvl(ryl, wy, a.filter);
            for (int v = 0; v < bh + 2 * ryl; ++v)
                for (int u = 0; u < bw; ++u)
                    TL[(size_t)v * bw + u] = GxBlur1D(khl, [&](int k) {
                        const int uu = u + k, vv = v - ryl;
                        if (uu < 0 || vv < 0 || uu >= bw || vv >= bh) return F4{};
                        return EL[(size_t)vv * bw + uu];
                    });
            for (int v = 0; v < bh; ++v)
                for (int u = 0; u < bw; ++u)
                    BL[(size_t)v * bw + u] = GxBlur1D(kvl, [&](int k) {
                        return TL[(size_t)(v + ryl + k) * bw + u];
                    });
            for (int j = 0; j < dst.h; ++j)
                for (int i = 0; i < dst.w; ++i) {
                    const float fx = (a.layer_x0 + (float)i + 0.5f) / (float)f - 0.5f - (float)bx0;
                    const float fy = (a.layer_y0 + (float)j + 0.5f) / (float)f - 0.5f - (float)by0;
                    const float x0f = std::floor(fx), y0f = std::floor(fy);
                    const float tx = fx - x0f, ty = fy - y0f;
                    int u0 = (int)x0f, v0 = (int)y0f;
                    int u1 = u0 + 1, v1 = v0 + 1;
                    u0 = u0 < 0 ? 0 : (u0 > bw - 1 ? bw - 1 : u0);
                    u1 = u1 < 0 ? 0 : (u1 > bw - 1 ? bw - 1 : u1);
                    v0 = v0 < 0 ? 0 : (v0 > bh - 1 ? bh - 1 : v0);
                    v1 = v1 < 0 ? 0 : (v1 > bh - 1 ? bh - 1 : v1);
                    const F4& b00 = BL[(size_t)v0 * bw + u0];
                    const F4& b10 = BL[(size_t)v0 * bw + u1];
                    const F4& b01 = BL[(size_t)v1 * bw + u0];
                    const F4& b11 = BL[(size_t)v1 * bw + u1];
                    const float c00 = (1.f - tx) * (1.f - ty), c10 = tx * (1.f - ty);
                    const float c01 = (1.f - tx) * ty, c11 = tx * ty;
                    F4& o = acc[(size_t)j * dst.w + i];
                    const F4 prev = first ? F4{} : o;
                    o = F4{prev.r + a.g[s] * (b00.r * c00 + b10.r * c10 + b01.r * c01 + b11.r * c11),
                           prev.g + a.g[s] * (b00.g * c00 + b10.g * c10 + b01.g * c01 + b11.g * c11),
                           prev.b + a.g[s] * (b00.b * c00 + b10.b * c10 + b01.b * c01 + b11.b * c11),
                           prev.a + a.g[s] * (b00.a * c00 + b10.a * c10 + b01.a * c01 + b11.a * c11)};
                }
            continue;
        }
        const GxKernel kh(a.rxs[s], wx, a.filter), kv(a.rys[s], wy, a.filter);
        for (int j = 0; j < eh; ++j)
            for (int i = 0; i < dst.w; ++i)
                T[(size_t)j * dst.w + i] = GxBlur1D(kh, [&](int k) { return E[(size_t)j * ew + i + a.rx + k]; });
        for (int j = 0; j < dst.h; ++j)
            for (int i = 0; i < dst.w; ++i) {
                const F4 b = GxBlur1D(kv, [&](int k) { return T[(size_t)(j + a.ry + k) * dst.w + i]; });
                F4& o = acc[(size_t)j * dst.w + i];
                const F4 prev = first ? F4{} : o;
                o = F4{prev.r + a.g[s] * b.r, prev.g + a.g[s] * b.g, prev.b + a.g[s] * b.b, prev.a + a.g[s] * b.a};
            }
    }
    if (a.flash) {
        // G = (1 - aF) G0 + aF G1 (MrdGlowFlashMix) over S = Front over Back
        // (MrdGlowFlashBase), through the usual composite reading S.
        std::vector<PxF> S((size_t)dst.w * dst.h);
        for (int j = 0; j < dst.h; ++j)
            for (int i = 0; i < dst.w; ++i) {
                const F4 f = GxTap(src, i + a.origin_x, j + a.origin_y);
                const F4 b = a.has_depth ? GxTap(depth, i + a.origin2_x, j + a.origin2_y) : F4{};
                const float oa = f.a + b.a * (1.f - f.a);
                const float inv = oa > 1e-6f ? 1.f / oa : 0.f;
                S[(size_t)j * dst.w + i] =
                    Traits<PxF>::store(F4{(f.r * f.a + b.r * b.a * (1.f - f.a)) * inv,
                                          (f.g * f.a + b.g * b.a * (1.f - f.a)) * inv,
                                          (f.b * f.a + b.b * b.a * (1.f - f.a)) * inv, oa});
                F4& g0 = acc1[(size_t)j * dst.w + i];
                const F4& g1 = acc2[(size_t)j * dst.w + i];
                const float k = f.a;
                g0 = F4{(1.f - k) * g0.r + k * g1.r, (1.f - k) * g0.g + k * g1.g, (1.f - k) * g0.b + k * g1.b,
                        (1.f - k) * g0.a + k * g1.a};
            }
        const ConstView<PxF> sv{S.data(), dst.w, dst.h, (std::ptrdiff_t)(dst.w * sizeof(PxF))};
        GlowFxArgs as = a;
        as.origin_x = 0;
        as.origin_y = 0;
        for (int j = 0; j < dst.h; ++j)
            for (int i = 0; i < dst.w; ++i)
                dst.at(i, j) = Traits<P>::store(GlowCompositePixel(sv, as, acc1[(size_t)j * dst.w + i], i, j));
        return;
    }
    for (int j = 0; j < dst.h; ++j)
        for (int i = 0; i < dst.w; ++i)
            dst.at(i, j) = Traits<P>::store(GlowCompositePixel(src, a, acc1[(size_t)j * dst.w + i], i, j));
}

template F4 GlowExtractPixel<PxF>(const ConstView<PxF>&, const GlowFxArgs&, int, int);
template F4 GlowCompositePixel<PxF>(const ConstView<PxF>&, const GlowFxArgs&, F4, int, int);
template void GlowFxRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const GlowFxArgs&);
template void GlowFxRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const GlowFxArgs&);
template void GlowFxRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const GlowFxArgs&);
template void GlowFxRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&,
                                const GlowFxArgs&);
template void GlowFxRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&,
                                 const GlowFxArgs&);
template void GlowFxRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&,
                                const GlowFxArgs&);
template float GlowDepthT<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const GlowFxArgs&, int, int);

}  // namespace mrd
