// mrd_core: gather-filter engine (mrd/gather.h). Device mirror:
// core/kernels/mrd_gather_device.h — same statements, same order.
#include "mrd/gather.h"

#include <algorithm>
#include <vector>

#include "mrd/noise.h"
#include "mrd/zap.h"

namespace mrd {
namespace {

template <class P>
inline F4 GTap(const ConstView<P>& s, int ix, int iy, WarpEdge e) {
    const int tx = WarpTap(ix, s.w, e), ty = WarpTap(iy, s.h, e);
    if (tx < 0 || ty < 0) return F4{};
    return Traits<P>::load(s.at(tx, ty));
}

inline float GAbs(float v) { return v < 0.f ? -v : v; }

// Soft-knee highlight (mirrors mrd::GlowKnee).
inline float GKnee(float c, float thr, float soft) {
    if (soft <= 0.f) return c > thr ? c - thr : 0.f;
    const float lo = thr - soft;
    if (c <= lo) return 0.f;
    if (c >= thr + soft) return c - thr;
    const float d = c - lo;
    return d * d / (4.f * soft);
}

inline float GSmooth(float e0, float e1, float x) {
    if (e1 <= e0) return x < e0 ? 0.f : 1.f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

inline float GLuma(const F4& c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

// Pixel-sort key of a straight color: 0 luma, 1 hue (0..1), 2 saturation,
// 3 brightness (max channel).
inline float GSortKey(const F4& c, int kind) {
    const float mx = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
    const float mn = c.r < c.g ? (c.r < c.b ? c.r : c.b) : (c.g < c.b ? c.g : c.b);
    if (kind == 3) return mx;
    if (kind == 2) return mx > 1e-6f ? (mx - mn) / mx : 0.f;
    if (kind == 1) {
        const float d = mx - mn;
        if (d <= 1e-6f) return 0.f;
        float hh;
        if (mx == c.r) hh = (c.g - c.b) / d;
        else if (mx == c.g) hh = (c.b - c.r) / d + 2.f;
        else hh = (c.r - c.g) / d + 4.f;
        hh = hh / 6.f;
        return hh < 0.f ? hh + 1.f : hh;
    }
    return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
}

// Dust / hair specks on three pseudo-depth layers (see kGatherDust). Returns
// {coverage, color hash, tone hash, 0} of the most covering speck.
inline F4 GDust(float fx, float fy, float cell, float density, float size, float hairs, float hairLen, float dx,
                float dy, float flick, float flickPhase, float aa, uint32_t salt) {
    const float kTau = 6.28318530717958647692f;
    float cov = 0.f, ch = 0.f, tone = 0.f;
    for (int L = 0; L < 3; ++L) {
        const float sc = L == 0 ? 0.6f : (L == 1 ? 1.f : 1.6f);
        const float dr = L == 0 ? 0.4f : (L == 1 ? 1.f : 1.8f);
        const float C = cell * sc;
        const float qx = fx - dx * dr, qy = fy - dy * dr;
        const float gx = std::floor(qx / C), gy = std::floor(qy / C);
        const uint32_t sl = salt ^ ((uint32_t)L * 0x9E3779B9u);
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
                const uint32_t ux = (uint32_t)(int32_t)(gx + (float)i);
                const uint32_t uy = (uint32_t)(int32_t)(gy + (float)j);
                if (Hash01(ux, uy, sl) >= density) continue;
                const float px = (gx + (float)i + Hash01(ux, uy, sl ^ 0x2C1B3C6Du)) * C;
                const float py = (gy + (float)j + Hash01(ux, uy, sl ^ 0x297A2D39u)) * C;
                const float b = 1.f - flick +
                                flick * (0.5f + 0.5f * std::sin(kTau * (flickPhase * (0.5f + Hash01(ux, uy, sl ^ 0x1B873593u)) +
                                                                          Hash01(ux, uy, sl ^ 0x7FEB352Du))));
                const float r = size * sc * (0.4f + 0.6f * Hash01(ux, uy, sl ^ 0x5851F42Du));
                const float ex = qx - px, ey = qy - py;
                float c = 0.f;
                if (Hash01(ux, uy, sl ^ 0x68E31DA4u) < hairs) {
                    const float th = kTau * Hash01(ux, uy, sl ^ 0x27220A95u);
                    const float h2 = 0.5f * hairLen * sc * (0.5f + 0.5f * Hash01(ux, uy, sl ^ 0x3C6EF372u));
                    const float cs = std::cos(th), sn = std::sin(th);
                    float al = ex * cs + ey * sn;
                    al = al < -h2 ? -h2 : (al > h2 ? h2 : al);
                    const float ox = ex - al * cs, oy = ey - al * sn;
                    const float w = r * 0.25f;
                    c = 1.f - GSmooth(w * 0.5f, w + aa, std::sqrt(ox * ox + oy * oy));
                } else {
                    c = 1.f - GSmooth(r * 0.5f, r + aa, std::sqrt(ex * ex + ey * ey));
                }
                c = c * b;
                if (c > cov) {
                    cov = c;
                    ch = Hash01(ux, uy, sl ^ 0x85EBCA6Bu);
                    tone = Hash01(ux, uy, sl ^ 0xC2B2AE35u);
                }
            }
    }
    return F4{cov, ch, tone, 0.f};
}

// Coverage of a column of rounded-rect holes centered at x = hx, every
// `pitch` along y (shifted by `off`); hole w x h, corner radius rad.
inline float GSprocket(float fx, float fy, float hx, float w, float h, float pitch, float rad, float off, float aa) {
    float ly = fy + off;
    ly = ly - pitch * std::floor(ly / pitch) - 0.5f * pitch;
    const float qx = GAbs(fx - hx) - (0.5f * w - rad), qy = GAbs(ly) - (0.5f * h - rad);
    const float mx = qx > 0.f ? qx : 0.f, my = qy > 0.f ? qy : 0.f;
    const float in = qx > qy ? qx : qy;
    const float sdf = std::sqrt(mx * mx + my * my) + (in < 0.f ? in : 0.f) - rad;
    return 1.f - GSmooth(-0.5f * aa, 0.5f * aa, sdf);
}

// Smooth-max helpers: x^8 and its root by squaring / square roots.
inline float GPow8(float x) {
    const float x2 = x * x;
    const float x4 = x2 * x2;
    return x4 * x4;
}
inline float GRoot8(float x) { return std::sqrt(std::sqrt(std::sqrt(x))); }

// Light over a straight source: premultiplied add, coverage max(rgb) capped.
inline F4 GLightOver(const F4& S, float gr, float gg, float gb, bool only) {
    const F4 s = only ? F4{} : S;
    float ga = gr > gg ? gr : gg;
    ga = ga > gb ? ga : gb;
    ga = ga > 1.f ? 1.f : (ga < 0.f ? 0.f : ga);
    const float oa = s.a + ga * (1.f - s.a);
    const float inv = 1.f / (oa > 1e-6f ? oa : 1e-6f);
    return F4{(s.r * s.a + gr) * inv, (s.g * s.a + gg) * inv, (s.b * s.a + gb) * inv, oa};
}

// Premultiplied bilinear at (pixel (bx, by)'s center) + (ox, oy): the offset's
// integer/fraction split is independent of where the checkout starts, so ROI
// renders match full-frame renders bit-exactly (WarpSample on absolute coords
// would round differently per origin).
template <class P>
F4 GSampleRel(const ConstView<P>& src, int bx, int by, float ox, float oy, WarpEdge e) {
    const float x0f = std::floor(ox), y0f = std::floor(oy);
    const float tx = ox - x0f, ty = oy - y0f;
    const int x0 = bx + (int)x0f, y0 = by + (int)y0f;
    if (tx == 0.f && ty == 0.f) return GTap(src, x0, y0, e);
    float pr = 0.f, pg = 0.f, pb = 0.f, pa = 0.f;
    for (int j = 0; j < 2; ++j) {
        const int iy = WarpTap(y0 + j, src.h, e);
        const float wy = j == 0 ? 1.f - ty : ty;
        for (int i = 0; i < 2; ++i) {
            const int ix = WarpTap(x0 + i, src.w, e);
            if (ix < 0 || iy < 0) continue;
            const float wx = i == 0 ? 1.f - tx : tx;
            const F4 c = Traits<P>::load(src.at(ix, iy));
            const float wa = wx * wy * c.a;
            pr += c.r * wa;
            pg += c.g * wa;
            pb += c.b * wa;
            pa += wa;
        }
    }
    if (pa <= 1e-9f) return F4{};
    const float inv = 1.f / pa;
    return F4{pr * inv, pg * inv, pb * inv, pa};
}

}  // namespace

// Directional blur (op 1): the per-tap weights of the four slots depend on
// the tap only — tabulated once per render (same GatherBlurWeight calls:
// bit-identical), as for the glint below.
struct DirTab {
    int R = 0;
    std::vector<float> wr, wg, wb, wl;  // index k + R
};

DirTab DirPrepare(const GatherArgs& a) {
    DirTab t;
    t.R = a.i[1];
    const int filt = a.i[0];
    for (int k = -t.R; k <= t.R; ++k) {
        t.wr.push_back(GatherBlurWeight(k, a.p[2], filt));
        t.wg.push_back(GatherBlurWeight(k, a.p[3], filt));
        t.wb.push_back(GatherBlurWeight(k, a.p[4], filt));
        t.wl.push_back(GatherBlurWeight(k, a.p[5], filt));
    }
    return t;
}

template <class P>
F4 DirPixel(const ConstView<P>& src, const GatherArgs& a, const DirTab& t, int cx, int cy, WarpEdge e) {
    const float* p = a.p;
    const int R = t.R;
    float nr = 0.f, ng = 0.f, nb = 0.f, dr = 0.f, dg = 0.f, db = 0.f, na = 0.f, wa = 0.f;
    for (int k = -R; k <= R; ++k) {
        const F4 c = GSampleRel(src, cx, cy, (float)k * p[0], (float)k * p[1], e);
        const size_t q = (size_t)(k + R);
        const float wr = t.wr[q];
        const float wg = t.wg[q];
        const float wb = t.wb[q];
        const float wl = t.wl[q];
        nr += wr * c.a * c.r;
        dr += wr * c.a;
        ng += wg * c.a * c.g;
        dg += wg * c.a;
        nb += wb * c.a * c.b;
        db += wb * c.a;
        na += wl * c.a;
        wa += wl;
    }
    return F4{dr > 1e-9f ? nr / dr : 0.f, dg > 1e-9f ? ng / dg : 0.f, db > 1e-9f ? nb / db : 0.f,
              wa > 0.f ? na / wa : 0.f};
}

// Glint / glare (op 9): the pixel-invariant parts — each ray's step, each
// streak step's taper weight and rainbow factors, the halo directions — are
// tabulated once per render with the same expressions the per-pixel loop used
// (bit-identical; GatherRender builds the table once, GatherPixel per call).
struct GlintTab {
    int nr = 1, m = 1, hs = 0;
    std::vector<float> dx, dy, w, fr, fg, fb, hx, hy;
    float hrad[3] = {0.f, 0.f, 0.f};
};

GlintTab GlintPrepare(const GatherArgs& a) {
    const float* p = a.p;
    const float kTau = 6.28318530717958647692f;
    GlintTab t;
    t.nr = a.i[0] < 1 ? 1 : (a.i[0] > 16 ? 16 : a.i[0]);
    t.m = a.i[1] < 1 ? 1 : a.i[1];
    for (int r = 0; r < t.nr; ++r) {
        const float th = p[1] + (float)r * kTau / (float)t.nr;
        t.dx.push_back(std::cos(th) * p[0]);
        t.dy.push_back(std::sin(th) * p[0]);
    }
    for (int s = 1; s <= t.m; ++s) {
        const float u = (float)s / (float)t.m;
        const float tw = 1.f - u;
        t.w.push_back(tw > 0.f ? std::pow(tw, p[5]) : 0.f);
        const float ph = u * p[9] + p[10];
        t.fr.push_back(0.5f + 0.5f * std::cos(kTau * ph));
        t.fg.push_back(0.5f + 0.5f * std::cos(kTau * (ph + 0.33333333f)));
        t.fb.push_back(0.5f + 0.5f * std::cos(kTau * (ph + 0.66666667f)));
    }
    t.hs = a.i[2] > 0 ? a.i[2] : 0;
    for (int q = 0; q < t.hs; ++q) {
        const float th = ((float)q + 0.5f) * kTau / (float)t.hs;
        t.hx.push_back(std::cos(th));
        t.hy.push_back(std::sin(th));
    }
    for (int ch = 0; ch < 3; ++ch) t.hrad[ch] = p[11] * (ch == 0 ? 1.f - p[13] : (ch == 1 ? 1.f : 1.f + p[13]));
    return t;
}

template <class P>
F4 GlintPixel(const ConstView<P>& src, const GatherArgs& a, const GlintTab& t, int cx, int cy, WarpEdge e) {
    const float* p = a.p;
    // Each ray keeps a SMOOTH max of its tapered hits, (sum x^8)^(1/8)
    // per channel: exactly the value for a single point light (a full
    // streak), only n^(1/8) for n equal hits (extended bright areas stay
    // bounded), and continuous in its inputs (no winner flips). Rays add.
    float ar = 0.f, ag = 0.f, ab = 0.f;
    for (int r = 0; r < t.nr; ++r) {
        const float dx = t.dx[(size_t)r], dy = t.dy[(size_t)r];
        float br = 0.f, bg = 0.f, bb = 0.f;
        for (int s = 1; s <= t.m; ++s) {
            const float w = t.w[(size_t)(s - 1)];
            const F4 c = GSampleRel(src, cx, cy, -dx * (float)s, -dy * (float)s, WarpEdge::Transparent);
            const float hr = GKnee(c.r, p[2], p[3]) * c.a;
            const float hg = GKnee(c.g, p[2], p[3]) * c.a;
            const float hb = GKnee(c.b, p[2], p[3]) * c.a;
            float cr, cg, cb;
            if (a.i[3] == 2) {
                const float L = (0.2126f * hr + 0.7152f * hg + 0.0722f * hb) * w;
                cr = L * t.fr[(size_t)(s - 1)];
                cg = L * t.fg[(size_t)(s - 1)];
                cb = L * t.fb[(size_t)(s - 1)];
            } else {
                cr = w * hr * p[6];
                cg = w * hg * p[7];
                cb = w * hb * p[8];
            }
            br += GPow8(cr);
            bg += GPow8(cg);
            bb += GPow8(cb);
        }
        ar += GRoot8(br);
        ag += GRoot8(bg);
        ab += GRoot8(bb);
    }
    const float k = p[4];
    ar = ar * k;
    ag = ag * k;
    ab = ab * k;
    if (t.hs > 0) {
        float hr = 0.f, hg = 0.f, hb = 0.f;
        for (int q = 0; q < t.hs; ++q) {
            const float ux = t.hx[(size_t)q], uy = t.hy[(size_t)q];
            for (int ch = 0; ch < 3; ++ch) {
                const float rad = t.hrad[ch];
                const F4 c = GSampleRel(src, cx, cy, ux * rad, uy * rad, WarpEdge::Transparent);
                const float cv = ch == 0 ? c.r : (ch == 1 ? c.g : c.b);
                const float h = GKnee(cv, p[2], p[3]) * c.a;
                if (ch == 0) hr += GPow8(h);
                if (ch == 1) hg += GPow8(h);
                if (ch == 2) hb += GPow8(h);
            }
        }
        const float hk = p[12] * p[4];
        ar += GRoot8(hr) * hk;
        ag += GRoot8(hg) * hk;
        ab += GRoot8(hb) * hk;
    }
    return GLightOver(GTap(src, cx, cy, e), ar, ag, ab, p[15] > 0.5f);
}

// Op 26 (kGatherSparkles) for dst pixel (x, y), src index (cx, cy); with a
// matte (index (mx, my) at this pixel) each sparkle is weighted by the matte
// at its center — mchan 1: premultiplied luma, 2: alpha (clamped to 0..1).
template <class P>
F4 SparklePixel(const ConstView<P>& src, const ConstView<P>* matte, int mchan, int mx, int my, const GatherArgs& a,
                int x, int y, int cx, int cy, WarpEdge e) {
    const float* p = a.p;
        const float kTau = 6.28318530717958647692f;
        const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
        const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
        const float C = p[0];
        const float gx = std::floor(fx / C), gy = std::floor(fy / C);
        const int np = a.i[0] > 4 ? 8 : 4;
        float fr = 0.f, fg = 0.f, fb = 0.f;
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
                const uint32_t ux = (uint32_t)(int32_t)(gx + (float)i);
                const uint32_t uy = (uint32_t)(int32_t)(gy + (float)j);
                if (Hash01(ux, uy, a.salt) >= p[1]) continue;
                const float bx = (gx + (float)i + Hash01(ux, uy, a.salt ^ 0x2C1B3C6Du)) * C;
                const float by = (gy + (float)j + Hash01(ux, uy, a.salt ^ 0x297A2D39u)) * C;
                const float tw = std::sin(kTau * (p[5] + Hash01(ux, uy, a.salt ^ 0x1B873593u)));
                float b = std::pow(tw > 0.f ? tw : 0.f, p[6]) * p[4];
                if (b <= 0.f) continue;
                const float L = p[2] * (0.5f + 0.5f * Hash01(ux, uy, a.salt ^ 0x5851F42Du));
                const float ex = fx - bx, ey = fy - by;
                const float cw = p[3] * p[15];
                const float reach = L + 5.f * cw;  // nothing beyond: bounds the bright-area read
                if (ex * ex + ey * ey > reach * reach) continue;
                if (p[13] > 0.f) {
                    const F4 sc = GSampleRel(src, cx, cy, (bx - fx) / a.inv_dsx, (by - fy) / a.inv_dsy, e);
                    b = b * GSmooth(p[13] - 0.1f, p[13] + 0.1f, GLuma(sc));
                    if (b <= 0.f) continue;
                }
                if (matte) {
                    const F4 mc = GSampleRel(*matte, mx, my, (bx - fx) / a.inv_dsx, (by - fy) / a.inv_dsy,
                                             WarpEdge::Transparent);
                    float mk = mchan == 2 ? mc.a : (0.2126f * mc.r + 0.7152f * mc.g + 0.0722f * mc.b) * mc.a;
                    mk = mk < 0.f ? 0.f : (mk > 1.f ? 1.f : mk);
                    b = b * mk;
                    if (b <= 0.f) continue;
                }
                float v = std::exp(-(ex * ex + ey * ey) / (2.f * cw * cw));
                for (int k = 0; k < np; ++k) {
                    const float th = p[10] + (float)k * kTau / (float)np;
                    const float along = ex * std::cos(th) + ey * std::sin(th);
                    if (along <= 0.f) continue;
                    const float across = -ex * std::sin(th) + ey * std::cos(th);
                    const float fall = 1.f - along / L;
                    if (fall <= 0.f) continue;
                    const float wd = p[3] * fall;
                    v += fall * fall * std::exp(-(across * across) / (2.f * wd * wd + 1e-6f));
                }
                float cr = p[7], cg = p[8], cb = p[9];
                if (p[11] > 0.5f) {
                    const float h = Hash01(ux, uy, a.salt ^ 0x68E31DA4u);
                    cr = 1.f - p[12] + p[12] * (0.5f + 0.5f * std::cos(kTau * h));
                    cg = 1.f - p[12] + p[12] * (0.5f + 0.5f * std::cos(kTau * (h - 0.33333333f)));
                    cb = 1.f - p[12] + p[12] * (0.5f + 0.5f * std::cos(kTau * (h - 0.66666667f)));
                }
                fr += v * b * cr;
                fg += v * b * cg;
                fb += v * b * cb;
            }
        return GLightOver(GTap(src, cx, cy, e), fr, fg, fb, p[14] > 0.5f);
}

template <class P>
F4 GatherPixel(const ConstView<P>& src, const GatherArgs& a, int x, int y) {
    const float* p = a.p;
    const WarpEdge e = a.edge;
    const int cx = x + a.origin_x, cy = y + a.origin_y;  // src index of this pixel
    switch (a.op) {
        case kGatherDirectional:
            return DirPixel(src, a, DirPrepare(a), cx, cy, e);
        case kGatherMotion: {
            const int n = a.i[0] < 1 ? 1 : a.i[0];
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float sx0 = a.layer_x0 - (float)a.origin_x, sy0 = a.layer_y0 - (float)a.origin_y;
            float pr = 0.f, pg = 0.f, pb = 0.f, pa = 0.f;
            for (int s = 0; s < n; ++s) {
                const float t = n > 1 ? (float)s / (float)(n - 1) : 0.5f;
                const float sc = p[2] + (p[3] - p[2]) * t;
                const float rot = p[4] + (p[5] - p[4]) * t;
                const float shx = p[6] + (p[8] - p[6]) * t;
                const float shy = p[7] + (p[9] - p[7]) * t;
                const float cs = std::cos(rot), sn = std::sin(rot);
                const float ux = lx - p[0] - shx, uy = ly - p[1] - shy;
                const float qx = p[0] + (cs * ux + sn * uy) / sc;
                const float qy = p[1] + (cs * uy - sn * ux) / sc;
                const F4 c = WarpSample(src, qx - sx0, qy - sy0, e);
                pr += c.r * c.a;
                pg += c.g * c.a;
                pb += c.b * c.a;
                pa += c.a;
            }
            const float inv = pa > 1e-9f ? 1.f / pa : 0.f;
            return F4{pr * inv, pg * inv, pb * inv, pa / (float)n};
        }
        case kGatherMedian: {
            constexpr int kCap = (2 * kGatherMaxMedianRadius + 1) * (2 * kGatherMaxMedianRadius + 1);
            float vr[kCap], vg[kCap], vb[kCap], va[kCap];
            const int R = a.i[0];
            int n = 0;
            for (int j = -R; j <= R; ++j) {
                for (int i = -R; i <= R; ++i) {
                    if (a.i[1] && i * i + j * j > R * R + R) continue;
                    const F4 c = GTap(src, cx + i, cy + j, e);
                    vr[n] = c.r;
                    vg[n] = c.g;
                    vb[n] = c.b;
                    va[n] = c.a;
                    ++n;
                }
            }
            const int k = n / 2;
            const F4 c0 = GTap(src, cx, cy, e);
            std::nth_element(vr, vr + k, vr + n);
            std::nth_element(vg, vg + k, vg + n);
            std::nth_element(vb, vb + k, vb + n);
            float al = c0.a;
            if (a.i[2]) {
                std::nth_element(va, va + k, va + n);
                al = va[k];
            }
            return F4{vr[k], vg[k], vb[k], al};
        }
        case kGatherConvolve: {
            float sr = 0.f, sg = 0.f, sb = 0.f, sa = 0.f;
            for (int j = 0; j < 5; ++j) {
                for (int i = 0; i < 5; ++i) {
                    const float w = p[j * 5 + i];
                    if (w == 0.f) continue;
                    const F4 c = GTap(src, cx + i - 2, cy + j - 2, e);
                    if (a.i[0] == 2) {
                        sr += w * c.r * c.a;
                        sg += w * c.g * c.a;
                        sb += w * c.b * c.a;
                        sa += w * c.a;
                    } else {
                        sr += w * c.r;
                        sg += w * c.g;
                        sb += w * c.b;
                    }
                }
            }
            float r, g, b, al;
            if (a.i[0] == 2) {
                const float A = sa * p[25];
                const float inv = A > 1e-6f ? p[25] / A : 0.f;
                r = sr * inv;
                g = sg * inv;
                b = sb * inv;
                al = A < 0.f ? 0.f : A;
            } else {
                r = sr * p[25];
                g = sg * p[25];
                b = sb * p[25];
                al = GTap(src, cx, cy, e).a;
            }
            r += p[26];
            g += p[26];
            b += p[26];
            if (a.i[1]) {
                r = GAbs(r);
                g = GAbs(g);
                b = GAbs(b);
            }
            return F4{r, g, b, al};
        }
        case kGatherBilateral: {
            const int R = a.i[0];
            const F4 c0 = GTap(src, cx, cy, e);
            float nr = 0.f, ng = 0.f, nb = 0.f, den = 0.f, ws = 0.f;
            for (int j = -R; j <= R; ++j) {
                for (int i = -R; i <= R; ++i) {
                    const int d2s = i * i + j * j;
                    if (d2s > R * R + R) continue;
                    const F4 c = GTap(src, cx + i, cy + j, e);
                    const float er = c.r - c0.r, eg = c.g - c0.g, eb = c.b - c0.b, ea = c.a - c0.a;
                    const float w = std::exp(-(float)d2s * p[0] -
                                             (er * er + eg * eg + eb * eb + ea * ea) * p[1]);
                    const float wa = w * c.a;
                    nr += wa * c.r;
                    ng += wa * c.g;
                    nb += wa * c.b;
                    den += wa;
                    ws += w;
                }
            }
            const float inv = den > 1e-9f ? 1.f / den : 0.f;
            return F4{nr * inv, ng * inv, nb * inv, den / ws};
        }
        case kGatherDeband: {
            const int R = a.i[0] < 1 ? 1 : a.i[0];
            const F4 c0 = GTap(src, cx, cy, e);
            float g = 0.f;
            for (int q = 0; q < 4; ++q) {
                const int ox = q == 0 ? 1 : (q == 1 ? -1 : 0);
                const int oy = q == 2 ? 1 : (q == 3 ? -1 : 0);
                const F4 nb = GTap(src, cx + ox, cy + oy, e);
                g = std::max(g, std::max(GAbs(nb.r - c0.r), std::max(GAbs(nb.g - c0.g), GAbs(nb.b - c0.b))));
            }
            const bool edge = g > p[1];
            if (a.i[1] == 2) {
                const float v = edge ? 1.f : 0.f;
                return F4{v, v, v, 1.f};
            }
            // Per-pixel reference offset, hashed at the FULL-RES layer position.
            const uint32_t ux = (uint32_t)(int32_t)std::floor((a.layer_x0 + (float)x + 0.5f) * a.inv_dsx);
            const uint32_t uy = (uint32_t)(int32_t)std::floor((a.layer_y0 + (float)y + 0.5f) * a.inv_dsy);
            const float h1 = Hash01(ux, uy, a.salt);
            const float h2 = Hash01(ux, uy, a.salt ^ 0x68E31DA4u);
            const float h3 = Hash01(ux, uy, a.salt ^ 0x2C1B3C6Du);
            int ox = (int)std::floor((2.f * h1 - 1.f) * (float)R + 0.5f);
            const int oy = (int)std::floor((2.f * h2 - 1.f) * (float)R + 0.5f);
            if (ox == 0 && oy == 0) ox = 1;
            const F4 r1 = GTap(src, cx + ox, cy + oy, e);
            const F4 r2 = GTap(src, cx - ox, cy - oy, e);
            const F4 r3 = GTap(src, cx - oy, cy + ox, e);
            const F4 r4 = GTap(src, cx + oy, cy - ox, e);
            float diff = 0.f;
            const F4 rs[4] = {r1, r2, r3, r4};
            for (int q = 0; q < 4; ++q) {
                diff = std::max(diff, std::max(GAbs(rs[q].r - c0.r),
                                               std::max(GAbs(rs[q].g - c0.g), GAbs(rs[q].b - c0.b))));
            }
            F4 o = c0;
            if (!edge) {
                if (diff < p[0]) {
                    o.r = (r1.r + r2.r + r3.r + r4.r) * 0.25f;
                    o.g = (r1.g + r2.g + r3.g + r4.g) * 0.25f;
                    o.b = (r1.b + r2.b + r3.b + r4.b) * 0.25f;
                }
                const float gr = (h3 - 0.5f) * p[2];
                o.r += gr;
                o.g += gr;
                o.b += gr;
            }
            return o;
        }
        case kGatherDefocus: {
            const int R = a.i[0], N = a.i[1];
            float nx[12], ny[12];
            const int n = N < 3 ? 0 : (N > 12 ? 12 : N);
            const float kPi = 3.14159265358979324f;
            for (int k = 0; k < n; ++k) {
                const float th = p[4] + ((float)k + 0.5f) * 2.f * kPi / (float)n;
                nx[k] = std::cos(th);
                ny[k] = std::sin(th);
            }
            const float invCos = n > 0 ? 1.f / std::cos(kPi / (float)n) : 1.f;
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float vx = (lx - p[12]) * p[14], vy = (ly - p[13]) * p[14];
            float rmax = p[0] > p[1] ? p[0] : p[1];
            rmax = rmax > p[2] ? rmax : p[2];
            rmax = rmax > p[3] ? rmax : p[3];
            float num[3] = {0.f, 0.f, 0.f}, den[3] = {0.f, 0.f, 0.f};
            float na = 0.f, wa = 0.f;
            for (int j = -R; j <= R; ++j) {
                for (int i = -R; i <= R; ++i) {
                    const float fi = (float)i, fj = (float)j;
                    const float rr = std::sqrt(fi * fi + fj * fj);
                    float M = rr;
                    if (n > 0) {
                        float md = -1e30f;
                        for (int k = 0; k < n; ++k) {
                            const float d = fi * nx[k] + fj * ny[k];
                            md = d > md ? d : md;
                        }
                        const float mp = md * invCos;
                        M = mp + (rr - mp) * p[5];
                    }
                    if (M > rmax + 1.f) continue;
                    const F4 c = GTap(src, cx + i, cy + j, e);
                    float w[4];
                    for (int ch = 0; ch < 4; ++ch) {
                        const float Rc = p[ch];
                        float wc = Rc - M + 0.5f;
                        wc = wc < 0.f ? 0.f : (wc > 1.f ? 1.f : wc);
                        if (p[9] > 0.f) {
                            float wr = M - Rc * p[9] + 0.5f;
                            wr = wr < 0.f ? 0.f : (wr > 1.f ? 1.f : wr);
                            wc = wc * wr;
                        }
                        if (p[10] != 0.f && Rc > 0.f) {
                            float q = M / Rc;
                            q = q > 1.f ? 1.f : q;
                            wc = wc * (1.f + p[10] * q * q);
                        }
                        if (p[11] > 0.f) {
                            const float ex = fi - vx * p[11] * Rc, ey = fj - vy * p[11] * Rc;
                            float wk = Rc - std::sqrt(ex * ex + ey * ey) + 0.5f;
                            wk = wk < 0.f ? 0.f : (wk > 1.f ? 1.f : wk);
                            wc = wc * wk;
                        }
                        w[ch] = wc;
                    }
                    const float cv[3] = {c.r, c.g, c.b};
                    for (int ch = 0; ch < 3; ++ch) {
                        float v = cv[ch];
                        if (p[6] != 1.f) v = v > 0.f ? std::pow(v, p[6]) : 0.f;
                        v = v + (v - p[7] > 0.f ? (v - p[7]) * p[8] : 0.f);
                        num[ch] += w[ch] * c.a * v;
                        den[ch] += w[ch] * c.a;
                    }
                    na += w[3] * c.a;
                    wa += w[3];
                }
            }
            float o[3];
            for (int ch = 0; ch < 3; ++ch) {
                float v = den[ch] > 1e-9f ? num[ch] / den[ch] : 0.f;
                if (p[6] != 1.f) v = v > 0.f ? std::pow(v, 1.f / p[6]) : 0.f;
                o[ch] = v;
            }
            return F4{o[0], o[1], o[2], wa > 0.f ? na / wa : 0.f};
        }
        case kGatherRays: {
            const int n = a.i[0] < 1 ? 1 : a.i[0];
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float sx0 = a.layer_x0 - (float)a.origin_x, sy0 = a.layer_y0 - (float)a.origin_y;
            float ar = 0.f, ag = 0.f, ab = 0.f;
            for (int s = 0; s < n; ++s) {
                const float t = ((float)s + 0.5f) / (float)n * p[2];
                const float qx = lx + (p[0] - lx) * t, qy = ly + (p[1] - ly) * t;
                const float w = std::exp(-p[6] * t);
                if (a.i[1] == 2) {
                    const int ix = (int)std::floor(qx - sx0), iy = (int)std::floor(qy - sy0);
                    float l[9];
                    for (int j = 0; j < 3; ++j)
                        for (int i = 0; i < 3; ++i) {
                            const F4 c = GTap(src, ix + i - 1, iy + j - 1, WarpEdge::Transparent);
                            l[j * 3 + i] = (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) * c.a;
                        }
                    const float gx = (l[2] + 2.f * l[5] + l[8]) - (l[0] + 2.f * l[3] + l[6]);
                    const float gy = (l[6] + 2.f * l[7] + l[8]) - (l[0] + 2.f * l[1] + l[2]);
                    float m = std::sqrt(gx * gx + gy * gy) * 0.25f * p[10] - p[3];
                    m = m < 0.f ? 0.f : (m > 1.f ? 1.f : m);
                    ar += w * m;
                    ag += w * m;
                    ab += w * m;
                } else {
                    const F4 c = WarpSample(src, qx - sx0, qy - sy0, WarpEdge::Transparent);
                    ar += w * GKnee(c.r, p[3], p[4]) * c.a;
                    ag += w * GKnee(c.g, p[3], p[4]) * c.a;
                    ab += w * GKnee(c.b, p[3], p[4]) * c.a;
                }
            }
            const float k = p[5] / (float)n;
            return GLightOver(GTap(src, cx, cy, e), ar * k * p[7], ag * k * p[8], ab * k * p[9],
                              p[15] > 0.5f);
        }
        case kGatherGlint:
            return GlintPixel(src, a, GlintPrepare(a), cx, cy, e);
        case kGatherFilmDamage: {
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            F4 c = GSampleRel(src, cx, cy, p[0], p[1], e);
            c.r = c.r * p[2];
            c.g = c.g * p[2];
            c.b = c.b * p[2];
            // Stains: large soft blotches multiplying toward a sepia tint.
            if (p[22] > 0.f) {
                const float n1 = ValueNoise01(fx, fy, p[23], (uint32_t)a.i[2]);
                const float n2 = ValueNoise01(fx, fy, p[23] * 0.37f, (uint32_t)a.i[2] ^ 0x68E31DA4u);
                const float m = GSmooth(0.62f, 0.78f, n1 * 0.7f + n2 * 0.3f) * p[22];
                c.r = c.r * (1.f + (0.82f - 1.f) * m);
                c.g = c.g * (1.f + (0.62f - 1.f) * m);
                c.b = c.b * (1.f + (0.42f - 1.f) * m);
            }
            // Scratches: long vertical lines with occasional breaks.
            const float target = p[5] > 0.f ? 1.f : 0.f;
            for (int k = 0; k < a.i[0] && k < 8; ++k) {
                const float d = GAbs(fx - p[6 + k]);
                if (d > p[4] * 2.f) continue;
                const float brk = Hash01((uint32_t)(int32_t)std::floor(fy / 37.f), (uint32_t)k, a.salt) > 0.25f ? 1.f : 0.3f;
                const float cov = (1.f - GSmooth(p[4] * 0.5f, p[4], d)) * brk * p[3];
                c.r = c.r + (target - c.r) * cov;
                c.g = c.g + (target - c.g) * cov;
                c.b = c.b + (target - c.b) * cov;
            }
            // Dust: at most one speck per cell of 8 speck sizes, 3x3 cells.
            if (p[14] > 0.f) {
                const float cell = p[15] * 8.f;
                const float gx = std::floor(fx / cell), gy = std::floor(fy / cell);
                float best = 0.f, light = 0.f;
                for (int j = -1; j <= 1; ++j)
                    for (int i = -1; i <= 1; ++i) {
                        const uint32_t ux = (uint32_t)(int32_t)(gx + (float)i), uy = (uint32_t)(int32_t)(gy + (float)j);
                        if (Hash01(ux, uy, a.salt) >= p[16]) continue;
                        const float px = (gx + (float)i + Hash01(ux, uy, a.salt ^ 0x2C1B3C6Du)) * cell;
                        const float py = (gy + (float)j + Hash01(ux, uy, a.salt ^ 0x297A2D39u)) * cell;
                        const float rad = p[15] * (0.3f + 0.7f * Hash01(ux, uy, a.salt ^ 0x5851F42Du));
                        const float ex = fx - px, ey = fy - py;
                        const float cov = 1.f - GSmooth(rad * 0.6f, rad, std::sqrt(ex * ex + ey * ey));
                        if (cov > best) {
                            best = cov;
                            light = Hash01(ux, uy, a.salt ^ 0x68E31DA4u) < p[17] ? 1.f : 0.f;
                        }
                    }
                const float cov = best * p[14];
                c.r = c.r + (light - c.r) * cov;
                c.g = c.g + (light - c.g) * cov;
                c.b = c.b + (light - c.b) * cov;
            }
            // Hairs: dark circular arcs.
            for (int k = 0; k < a.i[1] && k < 4; ++k) {
                const uint32_t hk = (uint32_t)k;
                const float hx = Hash01(hk, 1u, a.salt) * p[20], hy = Hash01(hk, 2u, a.salt) * p[21];
                const float hr = p[24] * (0.5f + Hash01(hk, 3u, a.salt));
                const float a0 = Hash01(hk, 4u, a.salt) * 6.2831853f;
                const float span = 0.6f + 1.2f * Hash01(hk, 5u, a.salt);
                const float vx = fx - hx, vy = fy - hy;
                const float rr = std::sqrt(vx * vx + vy * vy);
                if (GAbs(rr - hr) > p[19] * 2.f) continue;
                float th = std::atan2(vy, vx) - a0;
                th = th - 6.2831853f * std::floor(th / 6.2831853f);
                if (th > span) continue;
                const float cov = (1.f - GSmooth(p[19] * 0.4f, p[19], GAbs(rr - hr))) * p[18];
                c.r = c.r * (1.f - cov);
                c.g = c.g * (1.f - cov);
                c.b = c.b * (1.f - cov);
            }
            return c;
        }
        case kGatherVHS: {
            const float ly = a.layer_y0 + (float)y + 0.5f;
            const float v = ly / p[12];
            // Row offset: smooth 1-D noise over rows + the tracking band + head switch.
            const float rq = ly / p[1];
            const float r0 = std::floor(rq);
            const float rt = rq - r0;
            const float rs = rt * rt * (3.f - 2.f * rt);
            const float h0 = Hash01((uint32_t)(int32_t)r0, 7u, a.salt);
            const float h1 = Hash01((uint32_t)(int32_t)r0 + 1u, 7u, a.salt);
            float off = (2.f * (h0 + (h1 - h0) * rs) - 1.f) * p[0];
            const float bd = GAbs(v - p[2]);
            const float band = 1.f - GSmooth(p[3] * 0.25f, p[3] * 0.5f, bd);
            const uint32_t row = (uint32_t)(int32_t)std::floor(ly);
            off = off + band * p[4] * p[0] * (2.f * Hash01(row, 11u, a.salt) - 1.f) * 4.f;
            const float hs0 = 1.f - p[5];
            if (v > hs0 && p[5] > 0.f) off = off + p[6] * (v - hs0) / p[5];
            const F4 cl = GSampleRel(src, cx, cy, off, 0.f, e);
            const float Y = GLuma(cl);
            float cb = 0.f, cr = 0.f;
            const int nt = a.i[0] < 1 ? 1 : a.i[0];
            for (int k = 0; k < nt; ++k) {
                const float dxk = off + p[7] - p[8] * (float)k / (float)nt;
                const F4 cc = GSampleRel(src, cx, cy, dxk, 0.f, e);
                const float yk = GLuma(cc);
                cb += (cc.b - yk) / 1.8556f;
                cr += (cc.r - yk) / 1.5748f;
            }
            cb = cb / (float)nt * p[11];
            cr = cr / (float)nt * p[11];
            const float snow = (Hash01((uint32_t)(int32_t)std::floor(a.layer_x0 + (float)x), row, a.salt ^ 0x2C1B3C6Du) - 0.5f) *
                               (p[10] + band * p[4] * 0.5f);
            const float Yn = Y + snow;
            const float R = Yn + 1.5748f * cr;
            const float B = Yn + 1.8556f * cb;
            const float G = (Yn - 0.2126f * R - 0.0722f * B) / 0.7152f;
            return F4{R, G, B, cl.a};
        }
        case kGatherTVDamage: {
            const float ly = a.layer_y0 + (float)y + 0.5f;
            const float v = ly / p[1];
            // Roll: the frame wraps vertically; sample at the rolled layer row.
            float ry = ly + p[0];
            ry = ry - p[1] * std::floor(ry / p[1]);
            const float dy = ry - ly;
            const float wob = p[2] * std::sin(6.2831853f * (v * p[3] + p[4]));
            const F4 cm = GSampleRel(src, cx, cy, wob, dy, e);
            const F4 crs = GSampleRel(src, cx, cy, wob - p[5], dy, e);
            const F4 cbs = GSampleRel(src, cx, cy, wob + p[5], dy, e);
            float r = crs.r, g = cm.g, b = cbs.b;
            const float Y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            r = Y + (r - Y) * p[11];
            g = Y + (g - Y) * p[11];
            b = Y + (b - Y) * p[11];
            if (p[12] != 0.f) {
                r = r * (1.f - p[12]);
                g = g * (1.f - p[12]);
                b = b * (1.f - p[12]);
            }
            const float bs = 0.5f + 0.5f * std::sin(6.2831853f * (v * p[7] + p[8]));
            const float b2 = bs * bs;
            const float b4 = b2 * b2;
            const float bar = b4 * b4 * p[6];
            const uint32_t row = (uint32_t)(int32_t)std::floor(ly);
            const float n = (Hash01((uint32_t)(int32_t)std::floor(a.layer_x0 + (float)x), row, a.salt) - 0.5f) * p[9];
            const float sl = (row & 1u) ? 1.f - p[10] : 1.f;
            r = (r + bar + n) * sl;
            g = (g + bar + n) * sl;
            b = (b + bar + n) * sl;
            float al = cm.a;
            al = al > crs.a ? al : crs.a;
            al = al > cbs.a ? al : cbs.a;
            return F4{r, g, b, al};
        }
        case kGatherDigitalDamage: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float B = p[4];
            const float bxf = std::floor(lx / B), byf = std::floor(ly / B);
            const uint32_t bx = (uint32_t)(int32_t)bxf, by = (uint32_t)(int32_t)byf;
            // Row tearing: a horizontal segment of rows slides sideways.
            const uint32_t seg = (uint32_t)(int32_t)std::floor(ly / (B * 0.5f));
            float tear = 0.f;
            if (Hash01(seg, 3u, a.salt) < p[3]) tear = (2.f * Hash01(seg, 4u, a.salt) - 1.f) * p[9];
            if (Hash01(bx, by, a.salt) >= p[0]) {
                return GSampleRel(src, cx, cy, std::floor(tear), 0.f, e);
            }
            const float wsum = p[5] + p[6] + p[7] + p[8];
            const float pick = Hash01(bx, by, a.salt ^ 0x2C1B3C6Du) * (wsum > 0.f ? wsum : 1.f);
            // Block center (render px, relative to this pixel).
            const float ccx = (bxf + 0.5f) * B - lx, ccy = (byf + 0.5f) * B - ly;
            if (pick < p[5]) {
                const float sx = std::floor((2.f * Hash01(bx, by, a.salt ^ 0x297A2D39u) - 1.f) * p[1] + 0.5f) * B;
                const float sy = std::floor((2.f * Hash01(bx, by, a.salt ^ 0x5851F42Du) - 1.f) * p[1] + 0.5f) * B;
                return GSampleRel(src, cx, cy, sx + std::floor(tear), sy, e);
            }
            if (pick < p[5] + p[6]) {
                return GSampleRel(src, cx, cy, std::floor(ccx), std::floor(ccy), e);
            }
            if (pick < p[5] + p[6] + p[7]) {
                F4 c = GSampleRel(src, cx, cy, std::floor(ccx), std::floor(ccy), e);
                const float lv = p[2] > 1.f ? p[2] - 1.f : 1.f;
                const float hr = Hash01(bx, by, a.salt ^ 0x68E31DA4u);
                c.r = std::floor((c.r * 0.6f + hr * 0.6f) * lv + 0.5f) / lv;
                c.g = std::floor(c.g * lv + 0.5f) / lv;
                c.b = std::floor((c.b * 0.6f + (1.f - hr) * 0.6f) * lv + 0.5f) / lv;
                return c;
            }
            // Noise: 4x4 sub-blocks of random color.
            const uint32_t sx4 = (uint32_t)(int32_t)std::floor(lx / (B * 0.25f));
            const uint32_t sy4 = (uint32_t)(int32_t)std::floor(ly / (B * 0.25f));
            const F4 c0 = GTap(src, cx, cy, e);
            return F4{Hash01(sx4, sy4, a.salt ^ 1u), Hash01(sx4, sy4, a.salt ^ 2u), Hash01(sx4, sy4, a.salt ^ 3u), c0.a};
        }
        case kGatherJpeg: {
            const float kC[64] = {
                0.353553391f, 0.353553391f, 0.353553391f, 0.353553391f, 0.353553391f, 0.353553391f,
                0.353553391f, 0.353553391f, 0.490392640f, 0.415734806f, 0.277785117f, 0.097545161f,
                -0.097545161f, -0.277785117f, -0.415734806f, -0.490392640f, 0.461939766f,
                0.191341716f, -0.191341716f, -0.461939766f, -0.461939766f, -0.191341716f,
                0.191341716f, 0.461939766f, 0.415734806f, -0.097545161f, -0.490392640f,
                -0.277785117f, 0.277785117f, 0.490392640f, 0.097545161f, -0.415734806f,
                0.353553391f, -0.353553391f, -0.353553391f, 0.353553391f, 0.353553391f,
                -0.353553391f, -0.353553391f, 0.353553391f, 0.277785117f, -0.490392640f,
                0.097545161f, 0.415734806f, -0.415734806f, -0.097545161f, 0.490392640f,
                -0.277785117f, 0.191341716f, -0.461939766f, 0.461939766f, -0.191341716f,
                -0.191341716f, 0.461939766f, -0.461939766f, 0.191341716f, 0.097545161f,
                -0.277785117f, 0.415734806f, -0.490392640f, 0.490392640f, -0.415734806f,
                0.277785117f, -0.097545161f};
            const float kQy[64] = {
                16.f, 11.f, 10.f, 16.f, 24.f, 40.f, 51.f, 61.f, 12.f, 12.f, 14.f, 19.f, 26.f, 58.f,
                60.f, 55.f, 14.f, 13.f, 16.f, 24.f, 40.f, 57.f, 69.f, 56.f, 14.f, 17.f, 22.f, 29.f,
                51.f, 87.f, 80.f, 62.f, 18.f, 22.f, 37.f, 56.f, 68.f, 109.f, 103.f, 77.f, 24.f,
                35.f, 55.f, 64.f, 81.f, 104.f, 113.f, 92.f, 49.f, 64.f, 78.f, 87.f, 103.f, 121.f,
                120.f, 101.f, 72.f, 92.f, 95.f, 98.f, 112.f, 100.f, 103.f, 99.f};
            const float kQc[64] = {
                17.f, 18.f, 24.f, 47.f, 99.f, 99.f, 99.f, 99.f, 18.f, 21.f, 26.f, 66.f, 99.f, 99.f,
                99.f, 99.f, 24.f, 26.f, 56.f, 99.f, 99.f, 99.f, 99.f, 99.f, 47.f, 66.f, 99.f, 99.f,
                99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f,
                99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f,
                99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f, 99.f};
            const float q = p[0];
            const float B = 8.f * q;
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float bxf = std::floor(lx / B), byf = std::floor(ly / B);
            int u0 = (int)std::floor((lx - bxf * B) / q), v0 = (int)std::floor((ly - byf * B) / q);
            u0 = u0 < 0 ? 0 : (u0 > 7 ? 7 : u0);
            v0 = v0 < 0 ? 0 : (v0 > 7 ? 7 : v0);
            float sy[64], sb[64], sr[64];
            for (int j = 0; j < 8; ++j)
                for (int i = 0; i < 8; ++i) {
                    const float rx = bxf * B + ((float)i + 0.5f) * q - lx;
                    const float ry = byf * B + ((float)j + 0.5f) * q - ly;
                    const F4 c = GTap(src, cx + (int)std::floor(rx + 0.5f), cy + (int)std::floor(ry + 0.5f), e);
                    const float Y = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
                    sy[j * 8 + i] = Y;
                    sb[j * 8 + i] = (c.b - Y) / 1.8556f;
                    sr[j * 8 + i] = (c.r - Y) / 1.5748f;
                }
            const uint32_t ubx = (uint32_t)(int32_t)bxf, uby = (uint32_t)(int32_t)byf;
            const bool err = Hash01(ubx, uby, a.salt) < p[5];
            const int ak = 1 + (int)(Hash01(ubx, uby, a.salt ^ 0x68E31DA4u) * 62.99f);
            float rec[3];
            for (int ch = 0; ch < 3; ++ch) {
                const float* sv = ch == 0 ? sy : (ch == 1 ? sb : sr);
                float T[64], C[64];
                for (int u = 0; u < 8; ++u)
                    for (int j = 0; j < 8; ++j) {
                        float acc = 0.f;
                        for (int i = 0; i < 8; ++i) acc += sv[j * 8 + i] * kC[u * 8 + i];
                        T[u * 8 + j] = acc;
                    }
                for (int v = 0; v < 8; ++v)
                    for (int u = 0; u < 8; ++u) {
                        float acc = 0.f;
                        for (int j = 0; j < 8; ++j) acc += T[u * 8 + j] * kC[v * 8 + j];
                        const int band = u + v;
                        acc = acc * (band < 2 ? p[2] : (band < 6 ? p[3] : p[4]));
                        const float qt = ch == 0 ? kQy[v * 8 + u] : kQc[v * 8 + u];
                        float qs = std::floor((qt * p[1] + 50.f) / 100.f);
                        qs = (qs < 1.f ? 1.f : qs) / 255.f;
                        float cq = std::floor(acc / qs + 0.5f) * qs;
                        if (err && (v * 8 + u == 0 || v * 8 + u == ak))
                            cq = cq + (Hash01(ubx, uby, a.salt ^ (uint32_t)(ch * 8 + (v * 8 + u == 0 ? 1 : 2))) - 0.5f) * 2.f * p[6];
                        C[v * 8 + u] = cq;
                    }
                float val = 0.f;
                for (int v = 0; v < 8; ++v)
                    for (int u = 0; u < 8; ++u) val += C[v * 8 + u] * kC[u * 8 + u0] * kC[v * 8 + v0];
                rec[ch] = val;
            }
            const float R = rec[0] + 1.5748f * rec[2];
            const float Bl = rec[0] + 1.8556f * rec[1];
            const float G = (rec[0] - 0.2126f * R - 0.0722f * Bl) / 0.7152f;
            return F4{R, G, Bl, GTap(src, cx, cy, e).a};
        }
        case kGatherLensFlare: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float kTau = 6.28318530717958647692f;
            const float dx = lx - p[0], dy = ly - p[1];
            const float r2 = dx * dx + dy * dy;
            const float r = std::sqrt(r2);
            const float sc = p[5];
            // Glow + hot core.
            const float gs = p[9] * sc;
            float lum = std::exp(-r2 / (2.f * gs * gs)) * p[10];
            const float cs = 0.15f * gs;
            lum += std::exp(-r2 / (2.f * cs * cs)) * p[10] * 2.f;
            // Anamorphic streak.
            if (p[13] > 0.f) {
                const float ca = std::cos(p[14]), sa = std::sin(p[14]);
                const float sx = dx * ca + dy * sa, sy = -dx * sa + dy * ca;
                const float th = p[12] * sc, sl = p[11] * sc;
                lum += std::exp(-sy * sy / (2.f * th * th)) * std::exp(-GAbs(sx) / sl) * p[13];
            }
            // Star rays.
            if (p[16] > 0.f && p[15] >= 1.f) {
                const float ang = std::atan2(dy, dx) - p[18];
                const float cm = GAbs(std::cos(p[15] * ang * 0.5f));
                const float c2 = cm * cm;
                const float c4 = c2 * c2;
                const float c8 = c4 * c4;
                lum += c8 * c8 * std::exp(-r / (p[17] * sc)) * p[16];
            }
            float fr = lum * p[6], fg = lum * p[7], fb = lum * p[8];
            // Dispersed halo ring.
            if (p[21] > 0.f) {
                const float hw = p[20] * sc;
                for (int ch = 0; ch < 3; ++ch) {
                    const float R = p[19] * sc * (1.f + (float)(ch - 1) * p[22]);
                    const float dd = r - R;
                    const float h = std::exp(-dd * dd / (2.f * hw * hw)) * p[21];
                    if (ch == 0) fr += h;
                    if (ch == 1) fg += h;
                    if (ch == 2) fb += h;
                }
            }
            // Ghosts along the axis through the flare center.
            const int ng = a.i[0] < 0 ? 0 : (a.i[0] > 16 ? 16 : a.i[0]);
            const int np = a.i[1] < 3 ? 0 : (a.i[1] > 12 ? 12 : a.i[1]);
            const float axx = p[2] - p[0], axy = p[3] - p[1];
            for (int k = 0; k < ng; ++k) {
                const uint32_t uk = (uint32_t)k;
                const float t = 1.f + (0.2f + 1.8f * Hash01(uk, 1u, a.salt) - 1.f) * p[25];
                const float gx = p[0] + axx * t, gy = p[1] + axy * t;
                const float size = p[24] * sc * (0.3f + 1.2f * Hash01(uk, 2u, a.salt));
                const float ex = lx - gx, ey = ly - gy;
                const float er = std::sqrt(ex * ex + ey * ey);
                float M = er;
                if (np > 0) {
                    float md = -1e30f;
                    for (int q = 0; q < np; ++q) {
                        const float th = p[27] + ((float)q + 0.5f) * kTau / (float)np;
                        const float d = ex * std::cos(th) + ey * std::sin(th);
                        md = d > md ? d : md;
                    }
                    M = md / std::cos(3.14159265f / (float)np);
                }
                const float cov = 1.f - GSmooth(size * (1.f - p[26]), size, M);
                if (cov <= 0.f) continue;
                const float hue = Hash01(uk, 3u, a.salt);
                const float br = p[23] * (0.3f + 0.7f * Hash01(uk, 4u, a.salt)) * cov;
                fr += br * (0.6f + 0.4f * std::cos(kTau * hue)) * p[6];
                fg += br * (0.6f + 0.4f * std::cos(kTau * (hue + 0.33333333f))) * p[7];
                fb += br * (0.6f + 0.4f * std::cos(kTau * (hue + 0.66666667f))) * p[8];
            }
            return GLightOver(GTap(src, cx, cy, e), fr * p[4], fg * p[4], fb * p[4], p[28] > 0.5f);
        }
        case kGatherSpotlight: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            float gr = p[26], gg = p[27], gb = p[28];
            const int nl = a.i[0] < 1 ? 1 : (a.i[0] > 2 ? 2 : a.i[0]);
            for (int k = 0; k < nl; ++k) {
                const float* L = p + 13 * k;
                const float vx = lx - L[0], vy = ly - L[1], vz = -L[2];
                const float dist = std::sqrt(vx * vx + vy * vy + vz * vz);
                const float inv = dist > 1e-6f ? 1.f / dist : 0.f;
                const float c = (vx * L[3] + vy * L[4] + vz * L[5]) * inv;
                const float cone = GSmooth(L[7], L[6], c);
                const float lam = L[2] * inv;  // cos of incidence on the plane
                const float lam0 = L[2] / L[12];
                float fall = 1.f;
                if (p[29] > 0.f) fall = std::pow(L[12] * inv, p[29]);
                const float k0 = L[8] * cone * fall * (lam0 > 1e-6f ? lam / lam0 : 0.f);
                gr += k0 * L[9];
                gg += k0 * L[10];
                gb += k0 * L[11];
            }
            const F4 c0 = GTap(src, cx, cy, e);
            return F4{c0.r * gr, c0.g * gg, c0.b * gb, c0.a};
        }
        case kGatherHotspots: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            float fr = 0.f, fg = 0.f, fb = 0.f;
            const int ns = a.i[0] < 0 ? 0 : (a.i[0] > 4 ? 4 : a.i[0]);
            for (int k = 0; k < ns; ++k) {
                const float* S = p + 7 * k;
                const float dx = lx - S[0], dy = ly - S[1];
                const float r2 = dx * dx + dy * dy;
                const float sg = S[2] > 1e-3f ? S[2] : 1e-3f;
                const float cg = sg * 0.2f;
                const float v = (std::exp(-r2 / (2.f * sg * sg)) + p[28] * std::exp(-r2 / (2.f * cg * cg))) * S[3];
                fr += v * S[4];
                fg += v * S[5];
                fb += v * S[6];
            }
            return GLightOver(GTap(src, cx, cy, e), fr, fg, fb, p[29] > 0.5f);
        }
        case kGatherMuzzleFlash: {
            const F4 c0 = GTap(src, cx, cy, e);
            if (a.i[1] == 0) return p[19] > 0.5f ? F4{} : c0;
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float kTau = 6.28318530717958647692f;
            const float dx = lx - p[0], dy = ly - p[1];
            const float ca = std::cos(p[3]), sa = std::sin(p[3]);
            const float fx = dx * ca + dy * sa, fy = -dx * sa + dy * ca;
            const float r = std::sqrt(fx * fx + fy * fy);
            const float th = std::atan2(fy, fx);
            // Forward stretch: distances ahead of the muzzle count less.
            const float st = 1.f + p[4] * (fx > 0.f ? fx / (r > 1e-6f ? r : 1e-6f) : 0.f);
            const float rn = r / (p[2] * st);
            float v = std::exp(-rn * rn / (2.f * p[9] * p[9]));
            const int nr = a.i[0] < 0 ? 0 : (a.i[0] > 24 ? 24 : a.i[0]);
            for (int k = 0; k < nr; ++k) {
                const uint32_t uk = (uint32_t)k;
                const float ra = kTau * ((float)k + (Hash01(uk, 1u, a.salt) - 0.5f) * p[6]) / (float)nr;
                float da = th - ra;
                da = da - kTau * std::floor(da / kTau + 0.5f);
                const float len = 0.5f + Hash01(uk, 2u, a.salt) * p[6] + (1.f - p[6]) * 0.5f;
                const float aw = std::exp(-da * da / (2.f * p[7] * p[7]));
                const float along = 1.f - GSmooth(len * 0.3f, len, rn);
                v += aw * along;
            }
            v = v * p[8];
            // Inner -> mid -> outer color by distance.
            const float tt = rn > 1.f ? 1.f : rn;
            const float t1 = tt * 2.f > 1.f ? 1.f : tt * 2.f, t2 = tt * 2.f - 1.f > 0.f ? tt * 2.f - 1.f : 0.f;
            const float mr = p[10] + (p[13] - p[10]) * t1, mg = p[11] + (p[14] - p[11]) * t1, mb = p[12] + (p[15] - p[12]) * t1;
            const float cr = mr + (p[16] - mr) * t2, cg = mg + (p[17] - mg) * t2, cb = mb + (p[18] - mb) * t2;
            return GLightOver(c0, v * cr, v * cg, v * cb, p[19] > 0.5f);
        }
        case kGatherBokeh: {
            const float kTau = 6.28318530717958647692f;
            const float qx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx - p[17];
            const float qy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy - p[18];
            const int np = a.i[0] < 3 ? 0 : (a.i[0] > 12 ? 12 : a.i[0]);
            const float C = p[0];
            const float gx = std::floor(qx / C), gy = std::floor(qy / C);
            float fr = 0.f, fg = 0.f, fb = 0.f;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i) {
                    const uint32_t ux = (uint32_t)(int32_t)(gx + (float)i);
                    const uint32_t uy = (uint32_t)(int32_t)(gy + (float)j);
                    if (Hash01(ux, uy, a.salt) >= p[1]) continue;
                    const float bx = (gx + (float)i + Hash01(ux, uy, a.salt ^ 0x2C1B3C6Du)) * C;
                    const float by = (gy + (float)j + Hash01(ux, uy, a.salt ^ 0x297A2D39u)) * C;
                    float R = p[2] * (1.f + (2.f * Hash01(ux, uy, a.salt ^ 0x5851F42Du) - 1.f) * p[3]);
                    R = R < 0.5f ? 0.5f : (R > C ? C : R);
                    const float ex = qx - bx, ey = qy - by;
                    float M = std::sqrt(ex * ex + ey * ey);
                    if (np > 0) {
                        float md = -1e30f;
                        for (int k = 0; k < np; ++k) {
                            const float th = p[4] + ((float)k + 0.5f) * kTau / (float)np;
                            const float d = ex * std::cos(th) + ey * std::sin(th);
                            md = d > md ? d : md;
                        }
                        M = md / std::cos(3.14159265f / (float)np);
                    }
                    const float aa = R * p[5] > a.inv_dsx ? R * p[5] : a.inv_dsx;
                    float cov = 1.f - GSmooth(R - aa, R, M);
                    if (cov <= 0.f) continue;
                    cov = cov * (1.f + p[6] * GSmooth(R * 0.5f, R, M));
                    const float m = Hash01(ux, uy, a.salt ^ 0x68E31DA4u);
                    const float hj = (Hash01(ux, uy, a.salt ^ 0x27220A95u) - 0.5f) * p[13];
                    const float tw = 1.f - p[15] +
                                     p[15] * (0.5f + 0.5f * std::sin(kTau * (p[16] + Hash01(ux, uy, a.salt ^ 0x1B873593u))));
                    const float br = p[14] * (0.4f + 0.6f * Hash01(ux, uy, a.salt ^ 0x7FEB352Du)) * tw * cov;
                    fr += br * (p[7] + (p[10] - p[7]) * m) * (1.f + hj);
                    fg += br * (p[8] + (p[11] - p[8]) * m);
                    fb += br * (p[9] + (p[12] - p[9]) * m) * (1.f - hj);
                }
            return GLightOver(GTap(src, cx, cy, e), fr, fg, fb, p[19] > 0.5f);
        }
        case kGatherStarField: {
            const float kTau = 6.28318530717958647692f;
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx - p[14];
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy - p[15];
            const float aa = 0.5f * a.inv_dsx;
            float fr = 0.f, fg = 0.f, fb = 0.f;
            for (int L = 0; L < 2; ++L) {
                const float C = L == 0 ? p[0] : p[1];
                const uint32_t sl = a.salt ^ (L == 0 ? 0u : 0x5851F42Du);
                const float gx = std::floor(fx / C), gy = std::floor(fy / C);
                for (int j = -1; j <= 1; ++j)
                    for (int i = -1; i <= 1; ++i) {
                        const uint32_t ux = (uint32_t)(int32_t)(gx + (float)i);
                        const uint32_t uy = (uint32_t)(int32_t)(gy + (float)j);
                        if (Hash01(ux, uy, sl) >= p[2]) continue;
                        const float sx = (gx + (float)i + Hash01(ux, uy, sl ^ 0x2C1B3C6Du)) * C;
                        const float sy = (gy + (float)j + Hash01(ux, uy, sl ^ 0x297A2D39u)) * C;
                        const float s0 = p[3] * (0.5f + Hash01(ux, uy, sl ^ 0x68E31DA4u));
                        const float sg = s0 > aa ? s0 : aa;
                        const float ex = fx - sx, ey = fy - sy;
                        const float g = std::exp(-(ex * ex + ey * ey) / (2.f * sg * sg)) * (s0 * s0) / (sg * sg);
                        const float b = std::pow(Hash01(ux, uy, sl ^ 0x27220A95u), p[4]);
                        const float tw = 1.f - p[7] +
                                         p[7] * (0.5f + 0.5f * std::sin(kTau * (p[8] + Hash01(ux, uy, sl ^ 0x1B873593u))));
                        const float t = (Hash01(ux, uy, sl ^ 0x7FEB352Du) - 0.5f) * p[6];
                        const float v = g * b * tw * p[5];
                        fr += v * (1.f + t);
                        fg += v;
                        fb += v * (1.f - t);
                    }
            }
            if (p[9] > 0.f) {
                const float n = ValueNoise01(fx, fy, p[10], (uint32_t)a.i[1]) * 0.65f +
                                ValueNoise01(fx, fy, p[10] * 0.4f, (uint32_t)a.i[1] ^ 0x68E31DA4u) * 0.35f;
                const float m = (n - 0.45f > 0.f ? n - 0.45f : 0.f) * 2.f * p[9];
                fr += m * p[11];
                fg += m * p[12];
                fb += m * p[13];
            }
            if (a.i[0] == 2) return F4{fr, fg, fb, 1.f};
            return GLightOver(GTap(src, cx, cy, e), fr, fg, fb, false);
        }
        case kGatherLightLeaks: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            float org = 1.f;
            if (p[24] > 0.f) {
                const float nx = lx * a.inv_dsx - p[26], ny = ly * a.inv_dsy - p[27];
                const float n = ValueNoise01(nx, ny, p[25], a.salt ^ 0x68E31DA4u) * 0.65f +
                                ValueNoise01(nx, ny, p[25] * 0.45f, a.salt ^ 0x2C1B3C6Du) * 0.35f;
                org = 1.f - p[24] + p[24] * 2.f * n;
            }
            float fr = 0.f, fg = 0.f, fb = 0.f;
            const int nb = a.i[0] < 0 ? 0 : (a.i[0] > 4 ? 4 : a.i[0]);
            for (int k = 0; k < nb; ++k) {
                const float dx = (lx - p[4 * k]) / p[4 * k + 2], dy = (ly - p[4 * k + 1]) / p[4 * k + 3];
                const float g = std::exp(-0.5f * (dx * dx + dy * dy));
                const float m = Hash01((uint32_t)k, 9u, a.salt);
                fr += g * (p[16] + (p[19] - p[16]) * m);
                fg += g * (p[17] + (p[20] - p[17]) * m);
                fb += g * (p[18] + (p[21] - p[18]) * m);
            }
            fr = fr * p[22] * org;
            fg = fg * p[22] * org;
            fb = fb * p[22] * org;
            const F4 S = GTap(src, cx, cy, e);
            if (p[23] > 0.5f) {
                const float qr = fr > 1.f ? 1.f : fr, qg = fg > 1.f ? 1.f : fg, qb = fb > 1.f ? 1.f : fb;
                float ga = qr > qg ? qr : qg;
                ga = ga > qb ? ga : qb;
                const float sr = S.r * S.a, sg = S.g * S.a, sb = S.b * S.a;
                const float oa = S.a + ga * (1.f - S.a);
                const float inv = 1.f / (oa > 1e-6f ? oa : 1e-6f);
                return F4{(sr + qr - sr * qr) * inv, (sg + qg - sg * qg) * inv, (sb + qb - sb * qb) * inv, oa};
            }
            return GLightOver(S, fr, fg, fb, false);
        }
        case kGatherFlashbulbs: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            float fr = 0.f, fg = 0.f, fb = 0.f;
            const int nf = a.i[0] < 0 ? 0 : (a.i[0] > 6 ? 6 : a.i[0]);
            for (int k = 0; k < nf; ++k) {
                const float dx = lx - p[4 * k], dy = ly - p[4 * k + 1];
                const float r2 = dx * dx + dy * dy;
                const float sg = p[4 * k + 2] > 1e-3f ? p[4 * k + 2] : 1e-3f;
                const float cg = sg * 0.15f;
                const float v = (std::exp(-r2 / (2.f * sg * sg)) + p[28] * std::exp(-r2 / (2.f * cg * cg))) * p[4 * k + 3];
                fr += v * p[25];
                fg += v * p[26];
                fb += v * p[27];
            }
            F4 S = GTap(src, cx, cy, e);
            S.r = S.r * (1.f + p[24]);
            S.g = S.g * (1.f + p[24]);
            S.b = S.b * (1.f + p[24]);
            return GLightOver(S, fr, fg, fb, p[29] > 0.5f);
        }
        case kGatherCaustics: {
            const float kTau = 6.28318530717958647692f;
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx - p[10];
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy - p[11];
            const int nw = a.i[0] < 3 ? 3 : (a.i[0] > 16 ? 16 : a.i[0]);
            const float nrm = 1.f / std::sqrt((float)nw);
            // H = -sum s_k n_k n_k^T: tr H = -sum s_k and (Cauchy-Binet)
            // det H = sum_{j<k} s_j s_k (n_j x n_k)^2 — no cancellation for
            // near-parallel waves. Phase offsets wrap to [0,1) cycles.
            float sv[16], vx[16], vy[16];
            float tr = 0.f, dh = 0.f;
            for (int k = 0; k < nw; ++k) {
                const uint32_t uk = (uint32_t)k;
                const float th = p[13] + (Hash01(uk, 1u, a.salt) - 0.5f) * kTau * p[14];
                const float lam = p[0] * (1.f + (Hash01(uk, 2u, a.salt) - 0.5f) * p[12]);
                vx[k] = std::cos(th);
                vy[k] = std::sin(th);
                const float t = Hash01(uk, 3u, a.salt) + p[1] * (0.5f + Hash01(uk, 4u, a.salt));
                const float ph = kTau * ((fx * vx[k] + fy * vy[k]) / lam + (t - std::floor(t)));
                sv[k] = std::sin(ph) * nrm;
                tr -= sv[k];
                for (int j = 0; j < k; ++j) {
                    const float cr = vx[j] * vy[k] - vy[j] * vx[k];
                    dh += sv[j] * sv[k] * cr * cr;
                }
            }
            const float det = 1.f + p[2] * tr + p[2] * p[2] * dh;
            const float ad = GAbs(det) > 1e-3f ? GAbs(det) : 1e-3f;
            float v = std::pow(1.f / ad, p[3]);
            v = v < p[4] ? v : p[4];
            const F4 S = GTap(src, cx, cy, e);
            if (a.i[1] == 2) {
                return F4{S.r * (p[9] + v * p[5] * p[6]), S.g * (p[9] + v * p[5] * p[7]),
                          S.b * (p[9] + v * p[5] * p[8]), S.a};
            }
            const float li = (v - 1.f > 0.f ? v - 1.f : 0.f) * p[5];
            return GLightOver(S, li * p[6], li * p[7], li * p[8], false);
        }
        case kGatherInfiniteZoom: {
            const int K = a.i[0] < 1 ? 1 : (a.i[0] > 12 ? 12 : a.i[0]);
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float sx0 = a.layer_x0 - (float)a.origin_x, sy0 = a.layer_y0 - (float)a.origin_y;
            float pr = 0.f, pg = 0.f, pb = 0.f, pa = 0.f;
            for (int j = 0; j <= 2 * K; ++j) {
                const int k = a.i[1] ? j - K : K - j;
                const float kk = (float)k - p[3];
                const float f = std::exp(p[2] * kk);
                const float th = p[4] * kk;
                const float cs = std::cos(th), sn = std::sin(th);
                const float ux = lx - p[0], uy = ly - p[1];
                const float qx = p[0] + (cs * ux + sn * uy) / f;
                const float qy = p[1] + (cs * uy - sn * ux) / f;
                const F4 c = WarpSample(src, qx - sx0, qy - sy0, e);
                const float wgt = (1.f - pa) * c.a;
                pr += wgt * c.r;
                pg += wgt * c.g;
                pb += wgt * c.b;
                pa += wgt;
            }
            const float inv = pa > 1e-9f ? 1.f / pa : 0.f;
            return F4{pr * inv, pg * inv, pb * inv, pa};
        }
        case kGatherStreaks: {
            const int n = a.i[0] < 1 ? 1 : a.i[0];
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float sx0 = a.layer_x0 - (float)a.origin_x, sy0 = a.layer_y0 - (float)a.origin_y;
            float pr = 0.f, pg = 0.f, pb = 0.f;
            for (int s = 0; s < n; ++s) {
                const float t = n > 1 ? (float)s / (float)(n - 1) : 0.5f;
                const float sc = p[2] + (p[3] - p[2]) * t;
                const float rot = p[4] + (p[5] - p[4]) * t;
                const float shx = p[6] + (p[8] - p[6]) * t;
                const float shy = p[7] + (p[9] - p[7]) * t;
                const float cs = std::cos(rot), sn = std::sin(rot);
                const float ux = lx - p[0] - shx, uy = ly - p[1] - shy;
                const float qx = p[0] + (cs * ux + sn * uy) / sc;
                const float qy = p[1] + (cs * uy - sn * ux) / sc;
                const F4 c = WarpSample(src, qx - sx0, qy - sy0, e);
                const float l = GLuma(c);
                const float k = GKnee(l, p[10], p[11]) / (l > 1e-6f ? l : 1e-6f) * c.a;
                pr += c.r * k;
                pg += c.g * k;
                pb += c.b * k;
            }
            const float w = p[12] / (float)n;
            return GLightOver(GTap(src, cx, cy, e), pr * w * p[13], pg * w * p[14], pb * w * p[15], p[16] > 0.5f);
        }
        case kGatherSparkles:
            return SparklePixel<P>(src, nullptr, 0, 0, 0, a, x, y, cx, cy, e);
        case kGatherDust: {
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            const F4 d = GDust(fx, fy, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], a.salt);
            const F4 S = GTap(src, cx, cy, e);
            const bool light = a.i[0] == 2 || (a.i[0] == 3 && d.b > 0.5f);
            float cr = light ? p[14] : p[11], cg = light ? p[15] : p[12], cb = light ? p[16] : p[13];
            const float kTau = 6.28318530717958647692f;
            cr = cr * (1.f - p[17] + p[17] * (0.5f + 0.5f * std::cos(kTau * d.g)));
            cg = cg * (1.f - p[17] + p[17] * (0.5f + 0.5f * std::cos(kTau * (d.g - 0.33333333f))));
            cb = cb * (1.f - p[17] + p[17] * (0.5f + 0.5f * std::cos(kTau * (d.g - 0.66666667f))));
            const float k = d.r * p[10];
            return F4{S.r + (cr - S.r) * k, S.g + (cg - S.g) * k, S.b + (cb - S.b) * k, S.a};
        }
        case kGatherFilmStrip: {
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            // Picture: slipped by the roll, framed by frame lines, gate-weaved.
            const float per = p[1] + p[8];
            float yy = fy + p[7];
            yy = yy - per * std::floor(yy / per);
            F4 S;
            if (a.i[1] && yy >= p[1]) {
                S = F4{0.f, 0.f, 0.f, 1.f};
            } else {
                S = GSampleRel(src, cx, cy, -p[9] / a.inv_dsx, (yy - fy - p[10]) / a.inv_dsy, e);
            }
            if (fx < p[2] || fx > p[0] - p[2]) {
                const float hx = fx < p[2] ? 0.5f * p[2] : p[0] - 0.5f * p[2];
                const float hc = GSprocket(fx, fy, hx, p[3], p[4], p[5], p[6], p[7], p[17]);
                if (a.i[0] == 1) return F4{p[11], p[12], p[13], 1.f - hc};
                return F4{p[11] + (p[14] - p[11]) * hc, p[12] + (p[15] - p[12]) * hc, p[13] + (p[16] - p[13]) * hc, 1.f};
            }
            return S;
        }
        case kGatherGrunge: {
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            const int oc = a.i[0] < 1 ? 1 : (a.i[0] > 6 ? 6 : a.i[0]);
            F4 S = GTap(src, cx, cy, e);
            if (p[1] > 0.f) {
                const float n = Fbm01(fx, fy, p[0], a.salt, oc);
                const float m = GSmooth(p[2], p[2] + p[3], n) * p[1];
                S.r = S.r * (1.f - m + m * p[4]);
                S.g = S.g * (1.f - m + m * p[5]);
                S.b = S.b * (1.f - m + m * p[6]);
            }
            if (p[8] > 0.f) {
                const float g = 1.f - p[8] * Fbm01(fx, fy, p[7], a.salt ^ 0x68E31DA4u, oc);
                S.r = S.r * g;
                S.g = S.g * g;
                S.b = S.b * g;
            }
            if (p[12] > 0.f) {
                const F4 d = GDust(fx, fy, p[9], p[10], p[11], 0.3f, p[11] * 6.f, 0.f, 0.f, 0.f, 0.f, p[17],
                                   a.salt ^ 0x2C1B3C6Du);
                const float k = 1.f - d.r * p[12];
                S.r = S.r * k;
                S.g = S.g * k;
                S.b = S.b * k;
            }
            if (p[16] > 0.f) {
                const float col = std::floor(fx / p[13]);
                const uint32_t uc = (uint32_t)(int32_t)col;
                if (Hash01(uc, 17u, a.salt) < p[14]) {
                    const float sx = (col + Hash01(uc, 18u, a.salt)) * p[13];
                    const float y0 = Hash01(uc, 19u, a.salt) * 2000.f - 500.f;
                    const float y1 = y0 + 200.f + Hash01(uc, 20u, a.salt) * 3000.f;
                    const float inside = GSmooth(y0 - 20.f, y0, fy) * (1.f - GSmooth(y1, y1 + 20.f, fy));
                    const float c = (1.f - GSmooth(p[15] * 0.5f, p[15] + p[17], GAbs(fx - sx))) * inside * p[16];
                    S.r = S.r + (1.f - S.r) * c;
                    S.g = S.g + (1.f - S.g) * c;
                    S.b = S.b + (1.f - S.b) * c;
                }
            }
            return S;
        }
        case kGatherFilmBurn: {
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            F4 S = GTap(src, cx, cy, e);
            // Light bleed from the chosen edge(s), broken up by evolving noise.
            float de = 1e30f;
            if (a.i[0] != 2) de = fx;
            if (a.i[0] != 1) de = (p[0] - fx) < de ? (p[0] - fx) : de;
            const float t = 1.f - GSmooth(0.f, p[2], de);
            if (t > 0.f && p[3] > 0.f) {
                const float n = Fbm01(fx, fy - p[11] * 40.f, p[10], a.salt ^ 0x68E31DA4u, 3);
                const float k = t * (0.4f + 1.2f * n) * p[3];
                const float u = t * t;
                const float lr = (p[7] + (p[4] - p[7]) * u) * k, lg = (p[8] + (p[5] - p[8]) * u) * k,
                            lb = (p[9] + (p[6] - p[9]) * u) * k;
                S.r = S.r + lr - S.r * (lr < 1.f ? lr : 1.f);
                S.g = S.g + lg - S.g * (lg < 1.f ? lg : 1.f);
                S.b = S.b + lb - S.b * (lb < 1.f ? lb : 1.f);
            }
            // Sprocket holes on the bled side(s) (film base = black, holes = light).
            if (p[12] > 0.f) {
                float hc = 0.f;
                if (a.i[0] != 2 && fx < p[12]) hc = GSprocket(fx, fy, 0.5f * p[12], p[13], p[14], p[15], 0.3f * p[13], p[16], p[17]);
                if (a.i[0] != 1 && fx > p[0] - p[12])
                    hc = GSprocket(fx, fy, p[0] - 0.5f * p[12], p[13], p[14], p[15], 0.3f * p[13], p[16], p[17]);
                const bool margin = (a.i[0] != 2 && fx < p[12]) || (a.i[0] != 1 && fx > p[0] - p[12]);
                if (margin) {
                    S.r = hc * (1.f + p[3]);
                    S.g = hc * (0.8f + p[3] * 0.6f);
                    S.b = hc * (0.6f + p[3] * 0.2f);
                    S.a = 1.f;
                }
            }
            if (p[20] > 0.f) {
                const F4 d = GDust(fx, fy, 60.f, p[18], p[19], 0.35f, p[19] * 8.f, 0.f, 0.f, 0.f, 0.f, p[17], a.salt);
                const float k = d.r * p[20];
                const float c = d.b > 0.5f ? 1.f : 0.f;
                S.r = S.r + (c - S.r) * k;
                S.g = S.g + (c - S.g) * k;
                S.b = S.b + (c - S.b) * k;
            }
            if (p[21] > 0.f) {
                const float g = (Hash01((uint32_t)(int32_t)std::floor(fx), (uint32_t)(int32_t)std::floor(fy), a.salt ^ 0x1B873593u) - 0.5f) * p[21];
                S.r = S.r + g;
                S.g = S.g + g;
                S.b = S.b + g;
            }
            return S;
        }
        case kGatherLaser: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float vx = p[2] - p[0], vy = p[3] - p[1];
            const float len2 = vx * vx + vy * vy > 1e-6f ? vx * vx + vy * vy : 1e-6f;
            const float t1 = p[4], t0 = p[4] - p[5];
            float t = ((lx - p[0]) * vx + (ly - p[1]) * vy) / len2;
            t = t < t0 ? t0 : (t > t1 ? t1 : t);
            t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
            const float ex = lx - (p[0] + vx * t), ey = ly - (p[1] + vy * t);
            const float d2 = ex * ex + ey * ey;
            const float sc = 1.f + (p[12] - 1.f) * t;
            const float wc = p[6] * sc, wg = p[7] * sc;
            float on = 1.f;
            if (p[4] <= 0.f || t0 >= 1.f) on = 0.f;
            const float g = std::exp(-d2 / (2.f * wg * wg + 1e-6f)) * p[8] * on;
            const float c = std::exp(-d2 / (2.f * wc * wc + 1e-6f)) * p[13] * on;
            return GLightOver(GTap(src, cx, cy, e), g * p[9] + c, g * p[10] + c, g * p[11] + c, p[14] > 0.5f);
        }
        case kGatherAurora: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            // Catmull-Rom through 4 points as y(x): pick the segment by x.
            const float X0 = p[0], X1 = p[2], X2 = p[4], X3 = p[6];
            const float Y0 = p[1], Y1 = p[3], Y2 = p[5], Y3 = p[7];
            float ya, yb, yc, yd, u;
            if (lx < X1) {
                u = (lx - X0) / (X1 - X0 > 1e-3f ? X1 - X0 : 1e-3f);
                ya = Y0 - (Y1 - Y0); yb = Y0; yc = Y1; yd = Y2;
            } else if (lx < X2) {
                u = (lx - X1) / (X2 - X1 > 1e-3f ? X2 - X1 : 1e-3f);
                ya = Y0; yb = Y1; yc = Y2; yd = Y3;
            } else {
                u = (lx - X2) / (X3 - X2 > 1e-3f ? X3 - X2 : 1e-3f);
                ya = Y1; yb = Y2; yc = Y3; yd = Y3 + (Y3 - Y2);
            }
            u = u < 0.f ? 0.f : (u > 1.f ? 1.f : u);
            const float u2 = u * u, u3 = u2 * u;
            float yCurve = 0.5f * (2.f * yb + (yc - ya) * u + (2.f * ya - 5.f * yb + 4.f * yc - yd) * u2 +
                                   (3.f * yb - ya - 3.f * yc + yd) * u3);
            yCurve += p[8] * std::sin(6.28318530717958647692f * lx / p[9] + p[10]);
            const float h = yCurve - ly;  // height above the curve (render px)
            if (h < -3.f * p[11] * 0.05f - 2.f) return GTap(src, cx, cy, e);
            const float bottom = GSmooth(-0.05f * p[11] - 1.f, 0.f, h);
            const float fade = std::exp(-(h > 0.f ? h : 0.f) / (p[11] > 1e-3f ? p[11] : 1e-3f));
            const float n1 = ValueNoise01(lx, p[13] * 37.f, p[12], a.salt);
            const float n2 = ValueNoise01(lx * 3.1f, p[13] * 53.f + 11.f, p[12], a.salt ^ 0x68E31DA4u);
            const float rays = 0.35f + 0.65f * (0.6f * n1 + 0.4f * n2);
            const float k = bottom * fade * rays * p[20];
            const float tt = 1.f - fade;
            const float cr = p[14] + (p[17] - p[14]) * tt, cg = p[15] + (p[18] - p[15]) * tt,
                        cb = p[16] + (p[19] - p[16]) * tt;
            return GLightOver(GTap(src, cx, cy, e), k * cr, k * cg, k * cb, false);
        }
        case kGatherZap: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const F4 S = GTap(src, cx, cy, e);
            const int n = a.i[0] < 2 ? 2 : (a.i[0] > 9 ? 9 : a.i[0]);
            const int nb = a.i[1] < 1 ? 1 : (a.i[1] > 8 ? 8 : a.i[1]);
            const int oct = a.i[2] < 1 ? 1 : (a.i[2] > 6 ? 6 : a.i[2]);
            const int nbr = a.i[3] < 0 ? 0 : (a.i[3] > 3 ? 3 : a.i[3]);
            float total = 0.f;
            for (int j = 0; j + 1 < n; ++j) {
                const float sx = p[2 * j + 2] - p[2 * j], sy = p[2 * j + 3] - p[2 * j + 1];
                total += std::sqrt(sx * sx + sy * sy);
            }
            total = total > 1e-3f ? total : 1e-3f;
            const float wc = p[21] > 1e-3f ? p[21] : 1e-3f, wg = p[22] > 1e-3f ? p[22] : 1e-3f;
            const float reach = p[18] * 1.1f + 8.f * wg + 4.f * wc + 2.f;
            const float ex = p[2 * n - 2] - p[0], ey = p[2 * n - 1] - p[1];
            const float el2 = ex * ex + ey * ey > 1e-6f ? ex * ex + ey * ey : 1e-6f;
            float gp = ((lx - p[0]) * ex + (ly - p[1]) * ey) / el2;
            gp = gp < 0.f ? 0.f : (gp > 1.f ? 1.f : gp);
            float gs = 0.f, cs = 0.f;
            for (int b = 0; b < nb; ++b) {
                const uint32_t ub = (uint32_t)b;
                const uint32_t sb = a.salt + ub * 0x9E3779B9u;
                const float jx = (Hash01(ub, 1u, a.salt) - 0.5f) * 2.f * p[28];
                const float jy = (Hash01(ub, 2u, a.salt) - 0.5f) * 2.f * p[28];
                const float k0 = Hash01(ub, 3u, a.salt) * 97.f;
                const float br = 0.7f + 0.3f * Hash01(ub, 4u, a.salt);
                const float qx = lx - gp * jx, qy = ly - gp * jy;
                float dmin = 1e30f, gmin = 0.f, g0 = 0.f;
                for (int j = 0; j + 1 < n; ++j) {
                    const float sx = p[2 * j + 2] - p[2 * j], sy = p[2 * j + 3] - p[2 * j + 1];
                    const float L = std::sqrt(sx * sx + sy * sy);
                    if (L > 1e-3f) {
                        const ZD z = ZapSeg(qx, qy, p[2 * j], p[2 * j + 1], sx / L, sy / L, L, g0, total, p[18],
                                            p[19], k0, p[20], sb, oct, p[31], 0, reach);
                        if (z.d < dmin) {
                            dmin = z.d;
                            gmin = z.g;
                        }
                    }
                    g0 += L;
                }
                if (dmin < 1e29f) {
                    const float vis = GSmooth(p[29] - 0.02f, p[29], gmin) * (1.f - GSmooth(p[30], p[30] + 0.02f, gmin));
                    gs += std::exp(-dmin / wg) * vis * br;
                    cs += std::exp(-dmin * dmin / (2.f * wc * wc)) * vis * br;
                }
                for (int r = 0; r < nbr; ++r) {
                    const uint32_t ur = ub * 4u + (uint32_t)r;
                    const float ts = 0.15f + 0.6f * Hash01(ur, 5u, a.salt);
                    const float vb = GSmooth(p[29] - 0.02f, p[29], ts) * (1.f - GSmooth(p[30], p[30] + 0.02f, ts));
                    if (vb <= 0.f) continue;
                    // The root: the path point + tangent at arc ts x total, displaced like the bolt.
                    const float at = ts * total;
                    float ox = p[2 * n - 2], oy = p[2 * n - 1], tx = 1.f, ty = 0.f, acc = 0.f;
                    bool found = false;
                    for (int j = 0; j + 1 < n; ++j) {
                        const float sx = p[2 * j + 2] - p[2 * j], sy = p[2 * j + 3] - p[2 * j + 1];
                        const float L = std::sqrt(sx * sx + sy * sy);
                        if (!found && L > 1e-3f && at <= acc + L) {
                            const float f = (at - acc) / L;
                            ox = p[2 * j] + sx * f;
                            oy = p[2 * j + 1] + sy * f;
                            tx = sx / L;
                            ty = sy / L;
                            found = true;
                        }
                        acc += L;
                    }
                    float env = 4.f * ts * (1.f - ts);
                    env = std::sqrt(env < 0.f ? 0.f : (env > 1.f ? 1.f : env));
                    const float D = p[18] * env * ZFbm(k0 + at / p[19], p[20], sb, oct, p[31]);
                    ox = ox - ty * D + ts * jx;
                    oy = oy + tx * D + ts * jy;
                    const float ang = (0.35f + 0.5f * Hash01(ur, 6u, a.salt)) * (Hash01(ur, 7u, a.salt) < 0.5f ? -1.f : 1.f);
                    const float ca = std::cos(ang), sa = std::sin(ang);
                    const float bx = tx * ca - ty * sa, by = tx * sa + ty * ca;
                    const float bl = (0.08f + 0.2f * Hash01(ur, 8u, a.salt)) * total;
                    const ZD z = ZapSeg(lx, ly, ox, oy, bx, by, bl, 0.f, bl, 0.5f * p[18], p[19], k0 + 13.7f + 7.1f * (float)r,
                                        p[20], sb ^ 0x68E31DA4u, oct, p[31], 1, reach);
                    if (z.d < 1e29f) {
                        const float fade = (1.f - z.g) * 0.8f * vb * br;
                        const float wg2 = 0.7f * wg, wc2 = 0.7f * wc;
                        gs += std::exp(-z.d / wg2) * fade;
                        cs += std::exp(-z.d * z.d / (2.f * wc2 * wc2)) * fade;
                    }
                }
            }
            return GLightOver(S, gs * p[24] * p[25] + cs * p[23], gs * p[24] * p[26] + cs * p[23],
                              gs * p[24] * p[27] + cs * p[23], false);
        }
        case kGatherFilmLook: {
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            const F4 S = GTap(src, cx, cy, e);
            float r = S.r, g = S.g, b = S.b;
            // Soft focus + halation: 24 Vogel-disk taps, gaussian (sigma = radius / 2).
            if (p[3] > 0.f && (p[4] > 0.f || p[5] > 0.f)) {
                float br = 0.f, bg = 0.f, bb = 0.f, ba = 0.f, ws = 0.f, hs = 0.f;
                for (int k = 0; k < 24; ++k) {
                    const float rad = p[3] * std::sqrt(((float)k + 0.5f) / 24.f);
                    const float th = 2.39996323f * (float)k;
                    const F4 t = GSampleRel(src, cx, cy, rad * std::cos(th), rad * std::sin(th), e);
                    const float wv = std::exp(-2.f * rad * rad / (p[3] * p[3]));
                    br += t.r * t.a * wv;
                    bg += t.g * t.a * wv;
                    bb += t.b * t.a * wv;
                    ba += t.a * wv;
                    ws += wv;
                    hs += GKnee(GLuma(t), p[6], 0.1f) * t.a * wv;
                }
                if (ba > 1e-6f) {
                    r = r + (br / ba - r) * p[4];
                    g = g + (bg / ba - g) * p[4];
                    b = b + (bb / ba - b) * p[4];
                }
                const float hk = hs / ws * p[5];
                r += hk * p[7];
                g += hk * p[8];
                b += hk * p[9];
            }
            // Grade: exposure x white balance, contrast about the pivot, shoulder
            // roll-off, toe lift, saturation, colored fade of the blacks.
            float c3[3] = {r * p[10] * p[16], g * p[10] * p[17], b * p[10] * p[18]};
            for (int k = 0; k < 3; ++k) {
                float v = c3[k];
                if (v > 0.f) v = p[12] * std::pow(v / p[12], p[11]);
                if (v > 0.f) v = v * (1.f + p[14]) / (1.f + p[14] * v);
                c3[k] = p[13] + (1.f - p[13]) * v;
            }
            const float l = 0.2126f * c3[0] + 0.7152f * c3[1] + 0.0722f * c3[2];
            for (int k = 0; k < 3; ++k) {
                float v = l + (c3[k] - l) * p[15];
                const float o = v < 1.f ? 1.f - v : 0.f;
                c3[k] = v + p[19] * p[20 + k] * o;
            }
            // Vignette (frame-relative ellipse).
            if (p[23] > 0.f) {
                const float vx = fx / p[0] * 2.f - 1.f, vy = fy / p[1] * 2.f - 1.f;
                const float d = std::sqrt(0.5f * (vx * vx + vy * vy));
                const float v = GSmooth(p[24], p[24] + p[25], d) * p[23];
                for (int k = 0; k < 3; ++k) c3[k] = c3[k] * (1.f - v);
            }
            // Grain: mono value noise, strongest in the mid-tones.
            if (p[26] > 0.f) {
                const float n = 2.f * ValueNoise01(fx, fy, p[27], a.salt) - 1.f;
                const float lm = l < 0.f ? 0.f : (l > 1.f ? 1.f : l);
                const float k = n * p[26] * (0.35f + 2.6f * lm * (1.f - lm));
                for (int q = 0; q < 3; ++q) c3[q] = c3[q] + k;
            }
            return F4{S.r + (c3[0] - S.r) * p[28], S.g + (c3[1] - S.g) * p[28], S.b + (c3[2] - S.b) * p[28], S.a};
        }
        case kGatherSensorGrain: {
            // Per-channel value-noise grain (sizes p2..p4 x p1, amounts p5..p7
            // x p0) mixed from a shared mono field by Chroma p8, a 2x-size
            // clump octave mixed in by p12, weighted by the tonal response
            // (shadows p9 / mids p10 / highlights p11) and by shot noise
            // (sqrt of the luma, mix p13). Frame-anchored; alpha untouched.
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            const F4 S = GTap(src, cx, cy, e);
            const float l = GLuma(S);
            const float lm = l < 0.f ? 0.f : (l > 1.f ? 1.f : l);
            const float resp = p[9] * (1.f - lm) * (1.f - lm) + p[10] * 2.f * lm * (1.f - lm) + p[11] * lm * lm;
            const float shot = 1.f + p[13] * (std::sqrt(lm) - 1.f);
            const float k = p[0] * resp * shot;
            const float mono = (2.f * ValueNoise01(fx, fy, p[1], a.salt) - 1.f) * (1.f - p[12]) +
                               (2.f * ValueNoise01(fx, fy, 2.f * p[1], a.salt ^ 0x5BD1E995u) - 1.f) * p[12];
            float o[3] = {S.r, S.g, S.b};
            for (int q = 0; q < 3; ++q) {
                const uint32_t sq = a.salt + (uint32_t)(q + 1) * 0x9E3779B9u;
                const float cs = p[1] * p[2 + q];
                const float nc = (2.f * ValueNoise01(fx, fy, cs, sq) - 1.f) * (1.f - p[12]) +
                                 (2.f * ValueNoise01(fx, fy, 2.f * cs, sq ^ 0x5BD1E995u) - 1.f) * p[12];
                o[q] = o[q] + (mono + (nc - mono) * p[8]) * k * p[5 + q];
            }
            return F4{o[0], o[1], o[2], S.a};
        }
        case kGatherPixelSort: {
            // Lines along x (i0 = 0) or y (1) are cut into M-pixel chunks on a
            // per-line hashed grid (layer coords: ROI-independent); within a
            // chunk, each run of pixels whose key lies in [p0, p1] is sorted by
            // exact rank (ties by position). Output = the source pixel whose
            // rank is this pixel's place in its run (i2: 1 = descending).
            const F4 S = GTap(src, cx, cy, e);
            const int M = a.i[3] < 2 ? 2 : (a.i[3] > 64 ? 64 : a.i[3]);
            const int vert = a.i[0] == 1 ? 1 : 0;
            const int lxi = (int)std::floor(a.layer_x0 + 0.5f) + x, lyi = (int)std::floor(a.layer_y0 + 0.5f) + y;
            const int along = vert == 1 ? lyi : lxi;
            const int line = vert == 1 ? lxi : lyi;
            const int off = (int)(Hash01((uint32_t)line, 0x51u, a.salt) * (float)M);
            const int c0 = (int)std::floor((float)(along - off) / (float)M) * M + off;
            const int idx = along - c0;
            float kk[64];
            int ok[64];
            for (int j = 0; j < M; ++j) {
                const int d = j - idx;
                const int tx = vert == 1 ? cx : cx + d, ty = vert == 1 ? cy + d : cy;
                ok[j] = 0;
                kk[j] = 0.f;
                if (tx >= 0 && ty >= 0 && tx < src.w && ty < src.h) {
                    const F4 t = Traits<P>::load(src.at(tx, ty));
                    const float k = GSortKey(t, a.i[1]);
                    kk[j] = k;
                    ok[j] = (t.a > 0.f && k >= p[0] && k <= p[1]) ? 1 : 0;
                }
            }
            if (ok[idx] == 0) return S;
            int s0 = idx, s1 = idx;
            while (s0 > 0 && ok[s0 - 1] == 1) --s0;
            while (s1 < M - 1 && ok[s1 + 1] == 1) ++s1;
            const int n = s1 - s0 + 1;
            const int target = a.i[2] == 1 ? n - 1 - (idx - s0) : idx - s0;
            int pick = idx;
            for (int j = s0; j <= s1; ++j) {
                int r = 0;
                for (int m = s0; m <= s1; ++m)
                    if (kk[m] < kk[j] || (kk[m] == kk[j] && m < j)) ++r;
                if (r == target) pick = j;
            }
            const int d = pick - idx;
            return Traits<P>::load(src.at(vert == 1 ? cx : cx + d, vert == 1 ? cy + d : cy));
        }
        case kGatherPaint: {
            // Brush strokes on a jittered cell grid (cell p0, length p1, width
            // p2; a finer half-size layer where the luma gradient exceeds p7):
            // each stroke is a capsule along the isophote at its center (i1 = 0),
            // at angle p5 (1) or random (2), turned by up to p6; the topmost
            // (hashed z) covering stroke paints its center color with bristle
            // stripes (p8, p9), color variation (p10), optional impasto light
            // (p11 at angle p12), chalk paper breakup (p13, pressure p14) and
            // posterize (p19), over the source or paper (p15..p17, mix p18);
            // p20 darkens edges, p21 mixes the result over the source.
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const F4 S = GTap(src, cx, cy, e);
            float o0 = S.r + (p[15] - S.r) * p[18], o1 = S.g + (p[16] - S.g) * p[18], o2 = S.b + (p[17] - S.b) * p[18];
            float oa = S.a + (1.f - S.a) * p[18];
            const int nl = p[7] > 0.f ? 2 : 1;
            const float gd = p[22];
            for (int l = 0; l < nl; ++l) {
                const float G = l == 0 ? p[0] : 0.5f * p[0];
                const float L = l == 0 ? p[1] : 0.5f * p[1];
                const float W = l == 0 ? p[2] : 0.5f * p[2];
                const uint32_t ls = a.salt + (uint32_t)l * 0x9E3779B9u;
                const float gxf = std::floor(lx / G), gyf = std::floor(ly / G);
                const float reach = 0.5f * L + 0.5f * W + 1.f;
                float bz = -1.f, bc = 0.f, br = 0.f, bg = 0.f, bb = 0.f, ba = 0.f, bu = 0.f, bv = 0.f;
                float bnx = 0.f, bny = 0.f;
                uint32_t bh = 0u;
                for (int j = -2; j <= 2; ++j) {
                    for (int i = -2; i <= 2; ++i) {
                        const uint32_t uc = (uint32_t)(int32_t)(gxf + (float)i), vc = (uint32_t)(int32_t)(gyf + (float)j);
                        const float sx = (gxf + (float)i + 0.5f + (Hash01(uc, vc, ls ^ 0x1u) - 0.5f) * p[3]) * G;
                        const float sy = (gyf + (float)j + 0.5f + (Hash01(uc, vc, ls ^ 0x2u) - 0.5f) * p[3]) * G;
                        const float ox = sx - lx, oy = sy - ly;
                        if (ox * ox + oy * oy > reach * reach) continue;
                        const float z = Hash01(uc, vc, ls ^ 0x3u);
                        if (z <= bz) continue;
                        const float lr = GLuma(GSampleRel(src, cx, cy, ox + gd, oy, e)) - GLuma(GSampleRel(src, cx, cy, ox - gd, oy, e));
                        const float lu = GLuma(GSampleRel(src, cx, cy, ox, oy + gd, e)) - GLuma(GSampleRel(src, cx, cy, ox, oy - gd, e));
                        const float gm = std::sqrt(lr * lr + lu * lu);
                        if (l == 1 && gm < p[7]) continue;
                        float th = p[5];
                        if (a.i[1] == 0 && gm > 1e-4f) th = std::atan2(lu, lr) + 1.57079632679f;
                        else if (a.i[1] == 2) th = Hash01(uc, vc, ls ^ 0x4u) * 6.28318530718f;
                        th += (Hash01(uc, vc, ls ^ 0x5u) - 0.5f) * p[6];
                        const float tx = std::cos(th), ty = std::sin(th);
                        const float al = -ox * tx - oy * ty, pe = ox * ty - oy * tx;
                        const float da = std::fabs(al) - 0.5f * L + 0.5f * W;
                        const float dac = da > 0.f ? da : 0.f;
                        const float d = std::sqrt(dac * dac + pe * pe);
                        float cov = 0.5f * W - d + 0.5f;
                        cov = cov < 0.f ? 0.f : (cov > 1.f ? 1.f : cov);
                        if (cov <= 0.f) continue;
                        const F4 sc = GSampleRel(src, cx, cy, ox, oy, e);
                        if (sc.a <= 1e-3f) continue;  // no paint where the layer is empty
                        bz = z;
                        bc = cov;
                        br = sc.r;
                        bg = sc.g;
                        bb = sc.b;
                        ba = sc.a;
                        bu = al;
                        bv = pe;
                        bnx = -ty;
                        bny = tx;
                        bh = uc * 0x27D4EB2Du ^ vc;
                    }
                }
                if (bz >= 0.f) {
                    const float var = 1.f + (Hash01(bh, 7u, ls) - 0.5f) * p[10];
                    float cr = br * var, cg = bg * var, cb = bb * var;
                    if (p[19] > 0.f) {
                        cr = std::floor(cr * p[19] + 0.5f) / p[19];
                        cg = std::floor(cg * p[19] + 0.5f) / p[19];
                        cb = std::floor(cb * p[19] + 0.5f) / p[19];
                    }
                    const float u = bv / W * p[9] * 4.f, v = bu / (W * 4.f);
                    const float n0 = ValueNoise01(u, v, 1.f, ls ^ bh);
                    float k = 1.f + p[8] * (n0 - 0.5f);
                    if (p[11] > 0.f) {
                        const float n1 = ValueNoise01(u + 0.35f, v, 1.f, ls ^ bh);
                        const float lit = (n1 - n0) * 2.f - bv / W;
                        k += p[11] * lit * (bnx * std::cos(p[12]) + bny * std::sin(p[12]));
                    }
                    cr *= k;
                    cg *= k;
                    cb *= k;
                    float cv = bc;
                    if (p[13] > 0.f) {
                        const float gr = ValueNoise01(lx, ly, 1.5f, a.salt ^ 0x7F4A7C15u);
                        const float pr = p[14] * (1.f - 0.5f * std::fabs(2.f * bv / W));
                        cv *= 1.f - p[13] * GSmooth(pr - 0.15f, pr + 0.15f, gr);
                    }
                    o0 += (cr - o0) * cv;
                    o1 += (cg - o1) * cv;
                    o2 += (cb - o2) * cv;
                    oa += (ba - oa) * cv;
                }
            }
            if (p[20] > 0.f) {
                const float lr = GLuma(GSampleRel(src, cx, cy, 1.f, 0.f, e)) - GLuma(GSampleRel(src, cx, cy, -1.f, 0.f, e));
                const float lu = GLuma(GSampleRel(src, cx, cy, 0.f, 1.f, e)) - GLuma(GSampleRel(src, cx, cy, 0.f, -1.f, e));
                const float dk = GSmooth(0.08f, 0.3f, std::sqrt(lr * lr + lu * lu)) * p[20];
                o0 *= 1.f - dk;
                o1 *= 1.f - dk;
                o2 *= 1.f - dk;
            }
            return F4{S.r + (o0 - S.r) * p[21], S.g + (o1 - S.g) * p[21], S.b + (o2 - S.b) * p[21], S.a + (oa - S.a) * p[21]};
        }
        case kGatherStoneTile: {
            // Voronoi stones on a jittered grid (full-res cell p0, jitter p1):
            // the nearest center's color (x tone variation p9, surface texture
            // p10 at p11 x cell), a bevel lit from angle p8 (p6 over width p7)
            // toward the nearest Voronoi edge, grout (width p2, color
            // p3..p5, AA half-width p12) between the stones; p13 mixes.
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            const F4 S = GTap(src, cx, cy, e);
            const float G = p[0];
            const float gxf = std::floor(fx / G), gyf = std::floor(fy / G);
            float px9[9], py9[9];
            int best = 0;
            float bd = 1e30f;
            for (int j = -1; j <= 1; ++j) {
                for (int i = -1; i <= 1; ++i) {
                    const int k = (j + 1) * 3 + (i + 1);
                    const uint32_t uc = (uint32_t)(int32_t)(gxf + (float)i), vc = (uint32_t)(int32_t)(gyf + (float)j);
                    const float sx = (gxf + (float)i + 0.5f + (Hash01(uc, vc, a.salt ^ 0x1u) - 0.5f) * p[1]) * G;
                    const float sy = (gyf + (float)j + 0.5f + (Hash01(uc, vc, a.salt ^ 0x2u) - 0.5f) * p[1]) * G;
                    px9[k] = sx;
                    py9[k] = sy;
                    const float d = (sx - fx) * (sx - fx) + (sy - fy) * (sy - fy);
                    if (d < bd) {
                        bd = d;
                        best = k;
                    }
                }
            }
            float de = 1e30f, enx = 0.f, eny = 0.f;
            for (int k = 0; k < 9; ++k) {
                if (k == best) continue;
                const float dx = px9[k] - px9[best], dy = py9[k] - py9[best];
                const float len = std::sqrt(dx * dx + dy * dy);
                if (len < 1e-4f) continue;
                const float nx = dx / len, ny = dy / len;
                const float mx = 0.5f * (px9[k] + px9[best]), my = 0.5f * (py9[k] + py9[best]);
                const float dd = -((fx - mx) * nx + (fy - my) * ny);
                if (dd < de) {
                    de = dd;
                    enx = nx;
                    eny = ny;
                }
            }
            const int bi = best % 3 - 1, bj = best / 3 - 1;
            const uint32_t ub = (uint32_t)(int32_t)(gxf + (float)bi), vb = (uint32_t)(int32_t)(gyf + (float)bj);
            const F4 sc = GSampleRel(src, cx, cy, (px9[best] - fx) / a.inv_dsx, (py9[best] - fy) / a.inv_dsy, e);
            const float var = 1.f + (Hash01(ub, vb, a.salt ^ 0x3u) - 0.5f) * p[9];
            const float tex = 1.f + p[10] * (ValueNoise01(fx, fy, G * p[11], a.salt ^ 0x6A09E667u) - 0.5f);
            const float bev = 1.f - GSmooth(0.f, p[7], de);
            const float shade = 1.f + p[6] * bev * (enx * std::cos(p[8]) + eny * std::sin(p[8]));
            const float k = var * tex * shade;
            // Grout fades in with its width (no hairline at width 0).
            const float gw = p[2] < 2.f * p[12] ? p[2] / (2.f * p[12]) : 1.f;
            const float st = 1.f - (1.f - GSmooth(0.5f * p[2] - p[12], 0.5f * p[2] + p[12], de)) * gw;
            const float o0 = p[3] + (sc.r * k - p[3]) * st, o1 = p[4] + (sc.g * k - p[4]) * st, o2 = p[5] + (sc.b * k - p[5]) * st;
            const float oa = S.a + (sc.a - S.a) * st;
            return F4{S.r + (o0 - S.r) * p[13], S.g + (o1 - S.g) * p[13], S.b + (o2 - S.b) * p[13], S.a + (oa - S.a) * p[13]};
        }
        case kGatherDeinterlace: {
            // Rebuild the dropped field's rows (i0 = 0: odd rows, keeping the
            // upper field; 1: even rows) where the row combs against its
            // neighbours ((c - up)(c - down) above threshold p0; 0 = always):
            // i1 = 0 edge-based line averaging over 5 directions, 1 blend
            // (1-2-1), 2 duplicate the row above. i2 = 1 shows the comb matte.
            const F4 S = GTap(src, cx, cy, e);
            const int row = (int)std::floor(a.layer_y0 + 0.5f) + y;
            const int odd = (row & 1) != 0 ? 1 : 0;
            if (odd == a.i[0]) return a.i[2] == 1 ? F4{0.f, 0.f, 0.f, 1.f} : S;
            const F4 U = GTap(src, cx, cy - 1, WarpEdge::Hold), D = GTap(src, cx, cy + 1, WarpEdge::Hold);
            const float lc = GLuma(S), lu = GLuma(U), ld = GLuma(D);
            const float comb = (lc - lu) * (lc - ld);
            const float m = p[0] <= 0.f ? 1.f : GSmooth(p[0], 2.f * p[0], comb);
            if (a.i[2] == 1) return F4{m, m, m, 1.f};
            if (m <= 0.f) return S;
            F4 A1 = U, B1 = D;
            float wa = 0.5f, wb = 0.5f, ws = 0.f;
            if (a.i[1] == 1) {
                wa = 0.25f;
                wb = 0.25f;
                ws = 0.5f;
            } else if (a.i[1] == 2) {
                wa = 1.f;
                wb = 0.f;
            } else {
                int bdir = 0;
                float be = 1e30f;
                for (int d = -2; d <= 2; ++d) {
                    const float ev = std::fabs(GLuma(GTap(src, cx + d, cy - 1, WarpEdge::Hold)) - GLuma(GTap(src, cx - d, cy + 1, WarpEdge::Hold))) +
                                     0.01f * (float)(d < 0 ? -d : d);
                    if (ev < be) {
                        be = ev;
                        bdir = d;
                    }
                }
                A1 = GTap(src, cx + bdir, cy - 1, WarpEdge::Hold);
                B1 = GTap(src, cx - bdir, cy + 1, WarpEdge::Hold);
            }
            const float ra = A1.a * wa + B1.a * wb + S.a * ws;
            float rr = 0.f, rg = 0.f, rb = 0.f;
            if (ra > 1e-9f) {
                rr = (A1.r * A1.a * wa + B1.r * B1.a * wb + S.r * S.a * ws) / ra;
                rg = (A1.g * A1.a * wa + B1.g * B1.a * wb + S.g * S.a * ws) / ra;
                rb = (A1.b * A1.a * wa + B1.b * B1.a * wb + S.b * S.a * ws) / ra;
            }
            return F4{S.r + (rr - S.r) * m, S.g + (rg - S.g) * m, S.b + (rb - S.b) * m, S.a + (ra - S.a) * m};
        }
        case kGatherPixelMosh: {
            // Datamosh-style block smear: the frame is cut into full-res blocks
            // (p0); a block is corrupted with probability p1 (hashed per block
            // and glitch key salt); a corrupted block pulls the image from a
            // motion vector — a constant flow (p4, p5: render px) plus a smooth
            // noise field (p6 render px, scale p7 full-res) sampled at the
            // block center — smeared along it (p8: mix of the plain pull and a
            // 6-tap trail) with a chroma split (p9: R pulls further, B less).
            const float fx = (a.layer_x0 + (float)x + 0.5f) * a.inv_dsx;
            const float fy = (a.layer_y0 + (float)y + 0.5f) * a.inv_dsy;
            const F4 S = GTap(src, cx, cy, e);
            const float bxf = std::floor(fx / p[0]), byf = std::floor(fy / p[0]);
            const uint32_t ub = (uint32_t)(int32_t)bxf, vb = (uint32_t)(int32_t)byf;
            if (Hash01(ub, vb, a.salt) >= p[1]) return S;
            const float ccx = (bxf + 0.5f) * p[0], ccy = (byf + 0.5f) * p[0];
            const float vx = p[4] + p[6] * (2.f * ValueNoise01(ccx + p[10], ccy, p[7], a.salt ^ 0x1B873593u) - 1.f);
            const float vy = p[5] + p[6] * (2.f * ValueNoise01(ccx, ccy + p[10], p[7], a.salt ^ 0x68E31DA4u) - 1.f);
            const float sr = 1.f + p[9], sb = 1.f - p[9];
            const F4 R0 = GSampleRel(src, cx, cy, -vx * sr, -vy * sr, e);
            const F4 G0 = GSampleRel(src, cx, cy, -vx, -vy, e);
            const F4 B0 = GSampleRel(src, cx, cy, -vx * sb, -vy * sb, e);
            float r = R0.r, g = G0.g, b = B0.b, al = G0.a;
            if (p[8] > 0.f) {
                float tr = 0.f, tg = 0.f, tb = 0.f, ta = 0.f;
                for (int k = 0; k < 6; ++k) {
                    const float f = ((float)k + 0.5f) / 6.f;
                    const F4 t = GSampleRel(src, cx, cy, -vx * f, -vy * f, e);
                    tr += t.r * t.a;
                    tg += t.g * t.a;
                    tb += t.b * t.a;
                    ta += t.a;
                }
                if (ta > 1e-6f) {
                    r = r + (tr / ta - r) * p[8];
                    g = g + (tg / ta - g) * p[8];
                    b = b + (tb / ta - b) * p[8];
                }
                al = al + (ta / 6.f - al) * p[8];
            }
            return F4{S.r + (r - S.r) * p[11], S.g + (g - S.g) * p[11], S.b + (b - S.b) * p[11], S.a + (al - S.a) * p[11]};
        }
        case kGatherRamp: {
            // Multi-stop gradient: t along the shape (i0: 1 linear, 2 radial,
            // 3 angular, 4 reflected, 5 diamond) from start (p0, p1) to end
            // (p2, p3), repeated (i3: 0 clamp, 1 repeat, 2 mirror); i1 stops
            // (p4 + 4k: r, g, b, position; sorted) blended linearly or smoothly
            // (i2 = 2); +/- p29 dither; over the source by opacity p28.
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const F4 S = GTap(src, cx, cy, e);
            const float ex = p[2] - p[0], ey = p[3] - p[1];
            const float el2 = ex * ex + ey * ey > 1e-6f ? ex * ex + ey * ey : 1e-6f;
            const float el = std::sqrt(el2);
            const float dx = lx - p[0], dy = ly - p[1];
            float t;
            if (a.i[0] == 2) {
                t = std::sqrt(dx * dx + dy * dy) / el;
            } else if (a.i[0] == 3) {
                t = (std::atan2(dy, dx) - std::atan2(ey, ex)) * 0.15915494309189535f;
                t = t - std::floor(t);
            } else if (a.i[0] == 4) {
                t = std::fabs((dx * ex + dy * ey) / el2);
            } else if (a.i[0] == 5) {
                const float u = (dx * ex + dy * ey) / el2, v = (dx * -ey + dy * ex) / el2;
                t = std::fabs(u) + std::fabs(v);
            } else {
                t = (dx * ex + dy * ey) / el2;
            }
            if (a.i[3] == 1) {
                t = t - std::floor(t);
            } else if (a.i[3] == 2) {
                const float m = t - 2.f * std::floor(t * 0.5f);
                t = m > 1.f ? 2.f - m : m;
            }
            t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
            const int n = a.i[1] < 2 ? 2 : (a.i[1] > 6 ? 6 : a.i[1]);
            float r = p[4], g = p[5], b = p[6];
            for (int k = 0; k + 1 < n; ++k) {
                const float t0 = p[4 + 4 * k + 3], t1 = p[4 + 4 * k + 7];
                if (t >= t0) {
                    float f = t1 - t0 > 1e-6f ? (t - t0) / (t1 - t0) : 1.f;
                    f = f < 0.f ? 0.f : (f > 1.f ? 1.f : f);
                    if (a.i[2] == 2) f = f * f * (3.f - 2.f * f);
                    r = p[4 + 4 * k] + (p[8 + 4 * k] - p[4 + 4 * k]) * f;
                    g = p[5 + 4 * k] + (p[9 + 4 * k] - p[5 + 4 * k]) * f;
                    b = p[6 + 4 * k] + (p[10 + 4 * k] - p[6 + 4 * k]) * f;
                }
            }
            if (p[29] > 0.f) {
                const float dn = (Hash01((uint32_t)(int32_t)std::floor(lx), (uint32_t)(int32_t)std::floor(ly), 0x2545F491u) - 0.5f) * p[29];
                r += dn;
                g += dn;
                b += dn;
            }
            return F4{S.r + (r - S.r) * p[28], S.g + (g - S.g) * p[28], S.b + (b - S.b) * p[28], S.a + (1.f - S.a) * p[28]};
        }
        case kGatherDiffuse: {
            const uint32_t ix = (uint32_t)(int32_t)std::floor((a.layer_x0 + (float)x + 0.5f) * a.inv_dsx);
            const uint32_t iy = (uint32_t)(int32_t)std::floor((a.layer_y0 + (float)y + 0.5f) * a.inv_dsy);
            float ox = Hash01(ix, iy, a.salt) * 2.f - 1.f;
            float oy = Hash01(ix, iy, a.salt ^ 0x68E31DA4u) * 2.f - 1.f;
            if (a.i[0] == 2) {
                const float rr = std::sqrt(Hash01(ix, iy, a.salt ^ 0x2C1B3C6Du));
                const float th = (ox * 0.5f + 0.5f) * 6.2831853072f;
                ox = rr * std::cos(th);
                oy = rr * std::sin(th);
            }
            const int dx = (int)std::floor(ox * p[0] + 0.5f), dy = (int)std::floor(oy * p[1] + 0.5f);
            return GTap(src, cx + dx, cy + dy, e);
        }
        case kGatherPoints: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const F4 S = GTap(src, cx, cy, e);
            const int n = a.i[1] < 2 ? 2 : (a.i[1] > 6 ? 6 : a.i[1]);
            const float hq = (float)a.i[2] * 0.005f;
            float lg[6];
            float lmin = 1e30f;
            for (int k = 0; k < n; ++k) {
                const float dx = (lx - p[5 * k]) * a.inv_dsx, dy = (ly - p[5 * k + 1]) * a.inv_dsy;
                lg[k] = std::log(dx * dx + dy * dy + 1.f);
                lmin = lg[k] < lmin ? lg[k] : lmin;
            }
            float sw = 0.f, r = 0.f, g = 0.f, b = 0.f;
            for (int k = 0; k < n; ++k) {
                const float w = std::exp(-hq * (lg[k] - lmin));
                sw += w;
                r += w * p[5 * k + 2];
                g += w * p[5 * k + 3];
                b += w * p[5 * k + 4];
            }
            r = r / sw;
            g = g / sw;
            b = b / sw;
            if (p[31] > 0.f) {
                const float dn = (Hash01((uint32_t)(int32_t)std::floor(lx), (uint32_t)(int32_t)std::floor(ly), 0x2545F491u) - 0.5f) * p[31];
                r += dn;
                g += dn;
                b += dn;
            }
            const float o = p[30];
            if (a.i[3] == 0) {
                const float oa = S.a * (1.f - o) + o;
                const float inv = oa > 1e-6f ? 1.f / oa : 0.f;
                return F4{(S.r * S.a * (1.f - o) + r * o) * inv, (S.g * S.a * (1.f - o) + g * o) * inv,
                          (S.b * S.a * (1.f - o) + b * o) * inv, oa};
            }
            float br, bg, bb;
            if (a.i[3] == 1) {
                br = S.r * r;
                bg = S.g * g;
                bb = S.b * b;
            } else if (a.i[3] == 2) {
                br = 1.f - (1.f - S.r) * (1.f - r);
                bg = 1.f - (1.f - S.g) * (1.f - g);
                bb = 1.f - (1.f - S.b) * (1.f - b);
            } else if (a.i[3] == 3) {
                br = S.r + r;
                bg = S.g + g;
                bb = S.b + b;
            } else {
                br = S.r < 0.5f ? 2.f * S.r * r : 1.f - 2.f * (1.f - S.r) * (1.f - r);
                bg = S.g < 0.5f ? 2.f * S.g * g : 1.f - 2.f * (1.f - S.g) * (1.f - g);
                bb = S.b < 0.5f ? 2.f * S.b * b : 1.f - 2.f * (1.f - S.b) * (1.f - b);
            }
            return F4{S.r + (br - S.r) * o, S.g + (bg - S.g) * o, S.b + (bb - S.b) * o, S.a};
        }
        case kGatherMoon: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const F4 S = a.i[0] == 1 ? F4{} : GTap(src, cx, cy, e);
            const float dx = (lx - p[0]) / p[2], dy = (ly - p[1]) / p[2];
            const float r2 = dx * dx + dy * dy;
            const float r = std::sqrt(r2);
            float cov = (1.f - r) * p[2] + 0.5f;
            cov = cov < 0.f ? 0.f : (cov > 1.f ? 1.f : cov);
            float mr = 0.f, mg = 0.f, mb = 0.f;
            if (cov > 0.f) {
                float nx = dx, ny = dy, nz = 0.f;
                if (r2 < 1.f) {
                    nz = std::sqrt(1.f - r2);
                } else {
                    nx = dx / r;
                    ny = dy / r;
                }
                const float fx = nx * p[22] - ny * p[23], fy = nx * p[23] + ny * p[22];
                float fyc = fy < -1.f ? -1.f : (fy > 1.f ? 1.f : fy);
                const float su = std::atan2(fx, nz) * p[25] + 4096.f, sv = std::asin(fyc) * p[25] + 4096.f;
                float alb = 1.f;
                const float m = Fbm01(su, sv, p[25] * 0.9f, a.salt, 4);
                alb = alb * (1.f - p[9] * 0.55f * GSmooth(0.48f, 0.62f, m));
                float cr = 0.f;
                for (int oc = 0; oc < 2; ++oc) {
                    const float C = p[25] * (oc == 0 ? 0.35f : 0.12f);
                    const float gx = std::floor(su / C), gy = std::floor(sv / C);
                    const uint32_t sl = a.salt ^ (oc == 0 ? 0x68E31DA4u : 0x1B56C4E9u);
                    for (int j = -1; j <= 1; ++j)
                        for (int i = -1; i <= 1; ++i) {
                            const uint32_t ux = (uint32_t)(int32_t)(gx + (float)i);
                            const uint32_t uy = (uint32_t)(int32_t)(gy + (float)j);
                            if (Hash01(ux, uy, sl) >= 0.55f) continue;
                            const float ccx = (gx + (float)i + Hash01(ux, uy, sl ^ 0x2C1B3C6Du)) * C;
                            const float ccy = (gy + (float)j + Hash01(ux, uy, sl ^ 0x297A2D39u)) * C;
                            const float rc = C * (0.15f + 0.3f * Hash01(ux, uy, sl ^ 0x5851F42Du));
                            const float ex = su - ccx, ey = sv - ccy;
                            const float d = std::sqrt(ex * ex + ey * ey);
                            if (d > rc * 1.6f) continue;
                            const float q = (d - rc) / (0.18f * rc);
                            cr += 0.35f * std::exp(-q * q);
                            if (d < rc) cr -= 0.25f * (1.f - d / rc);
                        }
                }
                alb = alb * (1.f + p[10] * cr);
                alb = alb * (1.f + p[11] * 0.35f * (ValueNoise01(su, sv, p[25] * 0.03f + 1.f, a.salt ^ 0x3C6EF372u) - 0.5f));
                alb = alb > 0.f ? alb : 0.f;
                const float mu0 = nx * p[3] + ny * p[4] + nz * p[5];
                const float m0 = mu0 > 0.f ? mu0 : 0.f;
                const float L = 2.f * m0 / (m0 + nz + 0.05f) + p[12] * 0.15f;
                mr = p[6] * alb * L;
                mg = p[7] * alb * L;
                mb = p[8] * alb * L;
                mr = mr + (p[19] - mr) * p[18];
                mg = mg + (p[20] - mg) * p[18];
                mb = mb + (p[21] - mb) * p[18];
            }
            const float pa = cov + S.a * (1.f - cov);
            const float ipa = pa > 1e-6f ? 1.f / pa : 0.f;
            const F4 B = F4{(mr * cov + S.r * S.a * (1.f - cov)) * ipa, (mg * cov + S.g * S.a * (1.f - cov)) * ipa,
                            (mb * cov + S.b * S.a * (1.f - cov)) * ipa, pa};
            const float gl = (r > 1.f ? std::exp(-(r - 1.f) * p[2] / p[14]) : 0.f) * p[13] * 0.5f * (1.f + p[5]);
            return GLightOver(B, gl * p[15], gl * p[16], gl * p[17], false);
        }
        case kGatherPrismLens: {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float dx = lx - p[0], dy = ly - p[1];
            const float r = std::sqrt(dx * dx + dy * dy);
            const F4 S = GTap(src, cx, cy, e);
            const int nf = a.i[0] < 1 ? 1 : (a.i[0] > 12 ? 12 : a.i[0]);
            const float kTau = 6.28318530717958647692f;
            const float ring = GSmooth(p[2] * 0.9f, p[2] * 1.1f + 0.5f, r);
            if (ring <= 0.f) return S;
            float ang = std::atan2(dy, dx) - p[3];
            const float sec = kTau / (float)nf;
            ang = ang - sec * std::floor(ang / sec);
            const float kf = std::floor((std::atan2(dy, dx) - p[3]) / sec);
            const float fa = p[3] + (kf + 0.5f) * sec;
            const float edgeD = (ang < sec - ang ? ang : sec - ang);
            const float soft = GSmooth(0.f, p[6] > 1e-4f ? p[6] : 1e-4f, edgeD);
            const float ux = std::cos(fa), uy = std::sin(fa);
            const float dr = p[4] * (1.f - p[5]), db = p[4] * (1.f + p[5]);
            const F4 R = GSampleRel(src, cx, cy, -ux * dr, -uy * dr, e);
            const F4 G = GSampleRel(src, cx, cy, -ux * p[4], -uy * p[4], e);
            const F4 B = GSampleRel(src, cx, cy, -ux * db, -uy * db, e);
            const float m = ring * soft * p[7];
            return F4{S.r + (R.r - S.r) * m, S.g + (G.g - S.g) * m, S.b + (B.b - S.b) * m, S.a + (G.a - S.a) * m};
        }
        default:
            return GTap(src, cx, cy, e);
    }
}

template <class P>
void GatherRender(const ConstView<P>& src, const View<P>& dst, const GatherArgs& args) {
    if (args.op == kGatherDirectional) {
        const DirTab tab = DirPrepare(args);
        for (int y = 0; y < dst.h; ++y)
            for (int x = 0; x < dst.w; ++x)
                dst.at(x, y) = Traits<P>::store(
                    DirPixel(src, args, tab, x + args.origin_x, y + args.origin_y, args.edge));
        return;
    }
    if (args.op == kGatherGlint) {
        const GlintTab tab = GlintPrepare(args);
        for (int y = 0; y < dst.h; ++y)
            for (int x = 0; x < dst.w; ++x)
                dst.at(x, y) = Traits<P>::store(
                    GlintPixel(src, args, tab, x + args.origin_x, y + args.origin_y, args.edge));
        return;
    }
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            dst.at(x, y) = Traits<P>::store(GatherPixel(src, args, x, y));
        }
    }
}

template <class P>
F4 RaysMattePixel(const ConstView<P>& src, const ConstView<P>& matte, const GatherArgs& a, int mtype, float mx0,
                  float my0, int x, int y) {
    const float* p = a.p;
    const int cx = x + a.origin_x, cy = y + a.origin_y;
    const int n = a.i[0] < 1 ? 1 : a.i[0];
    const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
    const float sx0 = a.layer_x0 - (float)a.origin_x, sy0 = a.layer_y0 - (float)a.origin_y;
    float ar = 0.f, ag = 0.f, ab = 0.f;
    for (int s = 0; s < n; ++s) {
        const float t = ((float)s + 0.5f) / (float)n * p[2];
        const float qx = lx + (p[0] - lx) * t, qy = ly + (p[1] - ly) * t;
        const float w = std::exp(-p[6] * t);
        const int ix = (int)std::floor(qx - sx0), iy = (int)std::floor(qy - sy0);
        float l[9];
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i) {
                const F4 c = GTap(src, ix + i - 1, iy + j - 1, WarpEdge::Transparent);
                l[j * 3 + i] = (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) * c.a;
            }
        const float gx = (l[2] + 2.f * l[5] + l[8]) - (l[0] + 2.f * l[3] + l[6]);
        const float gy = (l[6] + 2.f * l[7] + l[8]) - (l[0] + 2.f * l[1] + l[2]);
        float m = std::sqrt(gx * gx + gy * gy) * 0.25f * p[10] - p[3];
        m = m < 0.f ? 0.f : (m > 1.f ? 1.f : m);
        const F4 mc = GTap(matte, (int)std::floor(qx - mx0), (int)std::floor(qy - my0), WarpEdge::Transparent);
        float mr, mg, mb;
        if (mtype == 2) {
            mr = mc.r * mc.a;
            mg = mc.g * mc.a;
            mb = mc.b * mc.a;
        } else {
            mr = (0.2126f * mc.r + 0.7152f * mc.g + 0.0722f * mc.b) * mc.a;
            mg = mr;
            mb = mr;
        }
        mr = mr > 0.f ? mr : 0.f;
        mg = mg > 0.f ? mg : 0.f;
        mb = mb > 0.f ? mb : 0.f;
        ar += w * m * mr;
        ag += w * m * mg;
        ab += w * m * mb;
    }
    const float k = p[5] / (float)n;
    return GLightOver(GTap(src, cx, cy, a.edge), ar * k * p[7], ag * k * p[8], ab * k * p[9], p[15] > 0.5f);
}

template <class P>
void SparklesMatteRender(const ConstView<P>& src, const ConstView<P>& matte, const View<P>& dst,
                         const GatherArgs& args, int mchan, int mox, int moy) {
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x)
            dst.at(x, y) = Traits<P>::store(SparklePixel(src, &matte, mchan, x + mox, y + moy, args, x, y,
                                                         x + args.origin_x, y + args.origin_y, args.edge));
}

template <class P>
void RaysMatteRender(const ConstView<P>& src, const ConstView<P>& matte, const View<P>& dst, const GatherArgs& args,
                     int mtype, float mx0, float my0) {
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x)
            dst.at(x, y) = Traits<P>::store(RaysMattePixel(src, matte, args, mtype, mx0, my0, x, y));
}

template F4 GatherPixel<Px8>(const ConstView<Px8>&, const GatherArgs&, int, int);
template F4 GatherPixel<Px16>(const ConstView<Px16>&, const GatherArgs&, int, int);
template F4 GatherPixel<PxF>(const ConstView<PxF>&, const GatherArgs&, int, int);
template void GatherRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const GatherArgs&);
template void GatherRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const GatherArgs&);
template void GatherRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const GatherArgs&);
template void SparklesMatteRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&,
                                       const GatherArgs&, int, int, int);
template void SparklesMatteRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&,
                                        const GatherArgs&, int, int, int);
template void SparklesMatteRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&,
                                       const GatherArgs&, int, int, int);
template void RaysMatteRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&,
                                   const GatherArgs&, int, float, float);
template void RaysMatteRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&,
                                    const GatherArgs&, int, float, float);
template void RaysMatteRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&,
                                   const GatherArgs&, int, float, float);

}  // namespace mrd
