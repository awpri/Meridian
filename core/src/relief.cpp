// mrd_core: relief & screen engine (mrd/relief.h). Device mirror:
// core/kernels/mrd_relief_device.h — same statements, same order.
#include "mrd/relief.h"

#include <vector>

#include "mrd/gather.h"
#include "mrd/noise.h"
#include "mrd/texture.h"

namespace mrd {
namespace {

template <class P>
inline F4 RlTap(const ConstView<P>& s, int ix, int iy, WarpEdge e) {
    const int tx = WarpTap(ix, s.w, e), ty = WarpTap(iy, s.h, e);
    if (tx < 0 || ty < 0) return F4{};
    return Traits<P>::load(s.at(tx, ty));
}

// Premultiplied bilinear at (bx, by) + (ox, oy), straight result + coverage
// (the gather engine's GSampleRel, restated).
template <class P>
F4 RlSampleRel(const ConstView<P>& src, int bx, int by, float ox, float oy, WarpEdge e) {
    const float x0f = std::floor(ox), y0f = std::floor(oy);
    const float tx = ox - x0f, ty = oy - y0f;
    const int x0 = bx + (int)x0f, y0 = by + (int)y0f;
    if (tx == 0.f && ty == 0.f) return RlTap(src, x0, y0, e);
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

// The smoothed plane: premultiplied, (dst.w + 2 bd) wide, with dst (x, y) at
// (x + bd, y + bd).
struct RlPlane {
    const F4* p;
    int pw, ph, bd;
    const F4& at(int x, int y) const { return p[(size_t)(y + bd) * pw + x + bd]; }
    // Plain bilinear (the plane is premultiplied) at (x, y) + (ox, oy),
    // clamped to the plane.
    F4 sample(int x, int y, float ox, float oy) const {
        const float x0f = std::floor(ox), y0f = std::floor(oy);
        const float tx = ox - x0f, ty = oy - y0f;
        const int x0 = x + (int)x0f, y0 = y + (int)y0f;
        float r = 0.f, g = 0.f, b = 0.f, a = 0.f;
        for (int j = 0; j < 2; ++j) {
            int iy = y0 + j + bd;
            iy = iy < 0 ? 0 : (iy > ph - 1 ? ph - 1 : iy);
            const float wy = j == 0 ? 1.f - ty : ty;
            for (int i = 0; i < 2; ++i) {
                int ix = x0 + i + bd;
                ix = ix < 0 ? 0 : (ix > pw - 1 ? pw - 1 : ix);
                const float w = (i == 0 ? 1.f - tx : tx) * wy;
                const F4& c = p[(size_t)iy * pw + ix];
                r += c.r * w;
                g += c.g * w;
                b += c.b * w;
                a += c.a * w;
            }
        }
        return F4{r, g, b, a};
    }
};

// Bilateral range weight between two premultiplied values (1 when off).
inline float RlRange(float dr, float dg, float db, float da, float range) {
    if (range <= 0.f) return 1.f;
    return std::exp(-(dr * dr + dg * dg + db * db + da * da) / (2.f * range * range));
}

// A lens-plane tap: the bumps pixel, or the noise lens at that pixel's
// full-res layer position (lx0, ly0 = layer coord of bumps index 0).
template <class P>
inline F4 RlLens(const ConstView<P>& b, int ix, int iy, const ReliefArgs& a, float lx0, float ly0) {
    if (a.lens_noise) {
        const float v = EvoFbm01((lx0 + (float)ix + 0.5f) * a.inv_dsx, (ly0 + (float)iy + 0.5f) * a.inv_dsy,
                                 a.noise_cell, a.noise_salt, a.noise_oct, a.noise_evo);
        return F4{v, v, v, 1.f};
    }
    return RlTap(b, ix, iy, a.plane_hold ? WarpEdge::Hold : WarpEdge::Transparent);
}

// H pass: premultiplied blur around bumps (bx, by); transparent outside (the edge pixel repeated with plane_hold).
template <class P>
F4 ReliefH(const ConstView<P>& b, int bx, int by, int r, float w, float range, const ReliefArgs& a,
           float lx0, float ly0) {
    const F4 c0 = RlLens(b, bx, by, a, lx0, ly0);
    const float qr = c0.r * c0.a, qg = c0.g * c0.a, qb = c0.b * c0.a;
    float sr = 0.f, sg = 0.f, sb = 0.f, sa = 0.f, ws = 0.f;
    for (int k = -r; k <= r; ++k) {
        const F4 c = RlLens(b, bx + k, by, a, lx0, ly0);
        const float pr = c.r * c.a, pg = c.g * c.a, pb = c.b * c.a;
        const float wk = GatherBlurWeight(k, w, 1) * RlRange(pr - qr, pg - qg, pb - qb, c.a - c0.a, range);
        sr += wk * pr;
        sg += wk * pg;
        sb += wk * pb;
        sa += wk * c.a;
        ws += wk;
    }
    const float inv = ws > 0.f ? 1.f / ws : 0.f;
    return F4{sr * inv, sg * inv, sb * inv, sa * inv};
}

// 1-D box-filtered coverage of the interval [-R, R] by a pixel [d - e, d + e].
inline float RlBand(float d, float R, float e) {
    const float hi = d + e < R ? d + e : R;
    const float lo = d - e > -R ? d - e : -R;
    const float c = (hi - lo) / (2.f * e);
    return c > 0.f ? (c < 1.f ? c : 1.f) : 0.f;
}

inline float RlSmooth(float e0, float e1, float x) {
    if (e1 <= e0) return x < e0 ? 0.f : 1.f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

// Outline coverage from the plane's luma gradient at dst (x, y).
inline float RlEdge(const RlPlane& pl, const ReliefArgs& a, int x, int y) {
    if (a.edge_gain <= 0.f) return 0.f;
    const float sx = a.gx * (ReliefHeight(pl.at(x + 1, y)) - ReliefHeight(pl.at(x - 1, y)));
    const float sy = a.gy * (ReliefHeight(pl.at(x, y + 1)) - ReliefHeight(pl.at(x, y - 1)));
    const float m = std::sqrt(sx * sx + sy * sy) * a.edge_gain;
    return RlSmooth(a.edge_thr, a.edge_thr + a.edge_soft, m);
}

// Luma slope of the plane at dst (x, y): central differences scaled by gx, gy.
inline void RlGrad(const RlPlane& pl, const ReliefArgs& a, int x, int y, float* gxo, float* gyo) {
    *gxo = a.gx * (ReliefHeight(pl.at(x + 1, y)) - ReliefHeight(pl.at(x - 1, y)));
    *gyo = a.gy * (ReliefHeight(pl.at(x, y + 1)) - ReliefHeight(pl.at(x, y - 1)));
}

inline float RlMag(const RlPlane& pl, const ReliefArgs& a, int x, int y) {
    float gx = 0.f, gy = 0.f;
    RlGrad(pl, a, x, y, &gx, &gy);
    return std::sqrt(gx * gx + gy * gy);
}

// Straight channel value of a premultiplied plane sample (paper when empty).
inline float RlStraight(float c, float a) { return a > 1e-6f ? c / a : 1.f; }

inline float RlClamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

inline float GAbsR(float v) { return v < 0.f ? -v : v; }

// Circle of confusion (render px) of a premultiplied depth-plane value. The
// depth is the PREMULTIPLIED luma (continuous where a depth pass's alpha
// fades out; identical for an opaque Z pass).
inline float RlCoC(const F4& p, const ReliefArgs& a) {
    float d = RlClamp01(ReliefHeight(p));
    if (a.depth_invert) d = 1.f - d;
    const float z = GAbsR(d - a.zfocus) - a.zdof;
    return a.zmax * RlClamp01((z > 0.f ? z : 0.f) / (a.zrange > 1e-4f ? a.zrange : 1e-4f));
}

// Coverage of the Euclidean dot of tone d at (u, v) in its cell; e = half a
// render px in cell units. Center region: ink inside radius sqrt(2d); corner
// region: ink outside a hole of radius sqrt(2 - 2d) about the corner.
inline float RlDot(float u, float v, float d, float e) {
    if (d <= 1e-4f) return 0.f;  // paper stays paper (luma rounding of white)
    if (d >= 1.f - 1e-4f) return 1.f;
    const float au = u < 0.f ? -u : u, av = v < 0.f ? -v : v;
    if (au + av > 1.f) {
        const float cu = au - 1.f, cv = av - 1.f;
        const float hr = 2.f - 2.f * d;
        return 1.f - RlBand(std::sqrt(cu * cu + cv * cv), std::sqrt(hr > 0.f ? hr : 0.f), e);
    }
    return RlBand(std::sqrt(u * u + v * v), std::sqrt(2.f * d), e);
}

// Screen k's dot coverage at layer point (lx, ly) for dst (x, y): the tone
// comes from the plane at the cell center through `tone`.
struct RlCell {
    float u, v, ox, oy;
};
inline RlCell RlScreen(float lx, float ly, float C, float cs, float sn) {
    const float ru = lx * cs + ly * sn, rv = -lx * sn + ly * cs;
    const float fu = std::floor(ru / C), fv = std::floor(rv / C);
    const float cu = (fu + 0.5f) * C, cv = (fv + 0.5f) * C;
    RlCell c;
    c.u = (ru / C - fu) * 2.f - 1.f;
    c.v = (rv / C - fv) * 2.f - 1.f;
    c.ox = cu * cs - cv * sn - lx;
    c.oy = cu * sn + cv * cs - ly;
    return c;
}

template <class P>
F4 ScreenPixel(const ConstView<P>& src, const RlPlane& pl, const ReliefArgs& a, int x, int y) {
    const F4 S0 = RlTap(src, x + a.origin_x, y + a.origin_y, WarpEdge::Hold);
    const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
    const float e = 1.f / a.cell;  // half a render px in cell units ([-1, 1] per cell)
    if (a.mode == kReliefRings) {
        const float dx = lx - a.ring_x, dy = ly - a.ring_y;
        const float t = std::sqrt(dx * dx + dy * dy) / a.cell;
        const float f = t - std::floor(t) - 0.5f;  // -0.5 .. 0.5 across a ring period
        const F4& p = pl.at(x, y);
        const float d = RlClamp01(1.f - RlStraight(ReliefHeight(p), p.a));
        const float cov = RlBand(f < 0.f ? -f : f, 0.5f * d, 0.5f * e);
        return F4{a.paper[0] + (a.ink[0] - a.paper[0]) * cov, a.paper[1] + (a.ink[1] - a.paper[1]) * cov,
                  a.paper[2] + (a.ink[2] - a.paper[2]) * cov, S0.a};
    }
    if (a.mode == kReliefDenoise || a.mode == kReliefBeauty) {
        const F4& p = pl.at(x, y);
        const float inv = p.a > 1e-6f ? 1.f / p.a : 0.f;
        const float qr = p.r * inv, qg = p.g * inv, qb = p.b * inv;
        const float ys = 0.2126f * S0.r + 0.7152f * S0.g + 0.0722f * S0.b;
        const float yp = 0.2126f * qr + 0.7152f * qg + 0.0722f * qb;
        const float cbs = (S0.b - ys) / 1.8556f, crs = (S0.r - ys) / 1.5748f;
        const float cbp = (qb - yp) / 1.8556f, crp = (qr - yp) / 1.5748f;
        float kl = 0.f, kc = 0.f, m = 0.f;
        if (a.mode == kReliefDenoise) {
            m = RlEdge(pl, a, x, y);
            if (a.show_matte) return F4{m, m, m, 1.f};
            kl = a.amt_l * (1.f - m);
            kc = a.amt_c * (1.f - m);
        } else {
            const float dcb = cbs - a.skin_cb, dcr = crs - a.skin_cr;
            const float dc = std::sqrt(dcb * dcb + dcr * dcr) / (a.skin_range > 1e-4f ? a.skin_range : 1e-4f);
            m = (1.f - RlSmooth(0.5f, 1.f, dc)) * RlSmooth(a.lo[0] - 0.1f, a.lo[0], ys) *
                (1.f - RlSmooth(a.hi[0], a.hi[0] + 0.1f, ys)) * S0.a;
            if (a.show_matte) return F4{m, m, m, 1.f};
            kl = a.amt_l * m;
            kc = a.amt_l * m;
        }
        const float yy = ys + (yp - ys) * kl;
        float cb = cbs + (cbp - cbs) * kc, cr = crs + (crp - crs) * kc;
        float gain = 1.f;
        if (a.mode == kReliefBeauty) {
            gain = 1.f + a.bright * m;
            cr = cr + a.warmth * 0.05f * m;
            cb = cb - a.warmth * 0.05f * m;
        }
        const float rr = yy + 1.5748f * cr, bb = yy + 1.8556f * cb;
        const float gg = (yy - 0.2126f * rr - 0.0722f * bb) / 0.7152f;
        return F4{rr * gain, gg * gain, bb * gain, S0.a};
    }
    if (a.mode == kReliefRelight) {
        float sx = 0.f, sy = 0.f;
        RlGrad(pl, a, x, y, &sx, &sy);
        const float inv = 1.f / std::sqrt(1.f + sx * sx + sy * sy);
        const float nx = -sx * inv, ny = -sy * inv, nz = inv;
        float dr = a.ambient, dg = a.ambient, db = a.ambient, sr = 0.f, sg = 0.f, sb = 0.f;
        const int nl = a.nlights < 1 ? 1 : (a.nlights > 2 ? 2 : a.nlights);
        for (int k = 0; k < nl; ++k) {
            const float vx = a.lp[k][0] - lx, vy = a.lp[k][1] - ly, vz = a.lp[k][2];
            const float dist = std::sqrt(vx * vx + vy * vy + vz * vz);
            const float il = dist > 1e-6f ? 1.f / dist : 0.f;
            const float ux = vx * il, uy = vy * il, uz = vz * il;
            const float ndl = nx * ux + ny * uy + nz * uz;
            const float q = dist / (a.lfall > 1e-3f ? a.lfall : 1e-3f);
            const float fall = 1.f / (1.f + q * q);
            const float d = (ndl > 0.f ? ndl : 0.f) * fall;
            dr += d * a.lc[k][0];
            dg += d * a.lc[k][1];
            db += d * a.lc[k][2];
            if (a.ks > 0.f) {
                const float hx = ux, hy = uy, hz = uz + 1.f;
                const float hn = 1.f / std::sqrt(hx * hx + hy * hy + hz * hz);
                const float ndh = (nx * hx + ny * hy + nz * hz) * hn;
                const float sp = a.ks * std::pow(ndh > 0.f ? ndh : 0.f, a.shin) * fall;
                sr += sp * a.lc[k][0];
                sg += sp * a.lc[k][1];
                sb += sp * a.lc[k][2];
            }
        }
        return F4{S0.r * dr + sr, S0.g * dg + sg, S0.b * db + sb, S0.a};
    }
    if (a.mode == kReliefDepthBlur) {
        // zkind 5 (Edge Blur): R from the plane's edges, gaussian taps, ungated.
        const bool edges = a.zkind == 5;
        const float R = edges ? a.zmax * RlSmooth(a.edge_thr, a.edge_thr + a.edge_soft, a.edge_gain * RlMag(pl, a, x, y))
                              : RlCoC(pl.at(x, y), a);
        if (a.zshow == 2) {
            const float v = R / (a.zmax > 1e-6f ? a.zmax : 1e-6f);
            return F4{v, v, v, 1.f};
        }
        if (a.zshow == 3) {
            const float k = R < 0.5f ? 0.5f : 0.f;
            return F4{S0.r + (a.ink[0] - S0.r) * k, S0.g + (a.ink[1] - S0.g) * k, S0.b + (a.ink[2] - S0.b) * k,
                      S0.a};
        }
        if (R <= 1e-3f) return S0;
        const int cx = x + a.origin_x, cy = y + a.origin_y;
        const int ns = a.samples < 4 ? 4 : (a.samples > 512 ? 512 : a.samples);
        const int nb = a.zblades < 3 ? 3 : (a.zblades > 12 ? 12 : a.zblades);
        float accR = 0.f, accG = 0.f, accB = 0.f, accA = 0.f, accW = 0.f;
        for (int i = 0; i < ns; ++i) {
            const float t = ((float)i + 0.5f) / (float)ns;
            const float rho = R * std::sqrt(t);
            const float an = (float)i * 2.39996322972865332f + a.zrot;
            const float ox = rho * std::cos(an), oy = rho * std::sin(an);
            float kw = 1.f;
            if (a.zkind == 1 || edges) {
                kw = std::exp(-2.f * t);
            } else if (a.zkind == 3) {
                float md = -1e30f;
                for (int k = 0; k < nb; ++k) {
                    const float th = a.zrot + ((float)k + 0.5f) * 6.28318530717958647692f / (float)nb;
                    const float d = ox * std::cos(th) + oy * std::sin(th);
                    md = d > md ? d : md;
                }
                kw = 1.f - RlSmooth(R - 1.f, R, md / std::cos(3.14159265f / (float)nb));
            } else if (a.zkind == 4) {
                kw = 0.15f + RlSmooth(0.55f, 0.9f, std::sqrt(t));
            }
            float w = kw;
            if (!edges) {
                const float Rs = RlCoC(pl.sample(x, y, ox, oy), a);
                w = kw * RlClamp01(Rs - rho + 1.f);
            }
            if (w <= 0.f) continue;
            const F4 c = RlSampleRel(src, cx, cy, ox, oy, WarpEdge::Hold);
            float r = c.r, g = c.g, b = c.b;
            if (a.zgamma > 1.f) {
                r = std::pow(r > 0.f ? r : 0.f, a.zgamma);
                g = std::pow(g > 0.f ? g : 0.f, a.zgamma);
                b = std::pow(b > 0.f ? b : 0.f, a.zgamma);
            }
            accR += w * r * c.a;
            accG += w * g * c.a;
            accB += w * b * c.a;
            accA += w * c.a;
            accW += w;
        }
        if (accW <= 0.f || accA <= 1e-9f) return S0;
        float r = accR / accA, g = accG / accA, b = accB / accA;
        if (a.zgamma > 1.f) {
            const float ig = 1.f / a.zgamma;
            r = std::pow(r, ig);
            g = std::pow(g, ig);
            b = std::pow(b, ig);
        }
        // Fade in over the first pixel of CoC (continuous at the focus edge).
        const float t = R < 1.f ? R : 1.f;
        const float ba = accA / accW;
        const float oa = S0.a + (ba - S0.a) * t;
        const float inv = oa > 1e-9f ? 1.f / oa : 0.f;
        return F4{(S0.r * S0.a + (r * ba - S0.r * S0.a) * t) * inv, (S0.g * S0.a + (g * ba - S0.g * S0.a) * t) * inv,
                  (S0.b * S0.a + (b * ba - S0.b * S0.a) * t) * inv, oa};
    }
    if (a.mode == kReliefMatte) {
        const F4& p = pl.at(x, y);
        const float m0 = a.matte_luma ? ReliefHeight(p) : p.a;
        const float span = a.hi[0] - a.lo[0] > 1e-4f ? a.hi[0] - a.lo[0] : 1e-4f;
        float m = RlClamp01((m0 - a.lo[0]) / span);
        if (a.matte_invert) m = 1.f - m;
        if (a.show_matte) return F4{m, m, m, 1.f};
        return F4{S0.r, S0.g, S0.b, a.matte_multiply ? S0.a * m : m};
    }
    if (a.mode == kReliefFog) {
        const F4& p = pl.at(x, y);
        float d = RlClamp01(RlStraight(ReliefHeight(p), p.a));
        if (a.depth_invert) d = 1.f - d;
        float t = 0.f;
        if (a.fog_kind == 2) {
            const float z = d - a.fog_near > 0.f ? d - a.fog_near : 0.f;
            t = 1.f - std::exp(-a.fog_density * z);
        } else {
            const float span = a.fog_far - a.fog_near > 1e-4f ? a.fog_far - a.fog_near : 1e-4f;
            t = RlClamp01((d - a.fog_near) / span);
        }
        t = t * a.fog_amount;
        return F4{S0.r + (a.ink[0] - S0.r) * t, S0.g + (a.ink[1] - S0.g) * t, S0.b + (a.ink[2] - S0.b) * t, S0.a};
    }
    if (a.mode == kReliefEdges) {
        float gx0 = 0.f, gy0 = 0.f;
        RlGrad(pl, a, x, y, &gx0, &gy0);
        const float m0 = std::sqrt(gx0 * gx0 + gy0 * gy0);
        float v = 0.f, cr = a.ink[0], cg = a.ink[1], cb = a.ink[2];
        if (a.edge_kind == 1) {
            const float mx = a.gx * (RlMag(pl, a, x + 1, y) - RlMag(pl, a, x - 1, y));
            const float my = a.gy * (RlMag(pl, a, x, y + 1) - RlMag(pl, a, x, y - 1));
            v = std::sqrt(mx * mx + my * my) * 10.f;
        } else if (a.edge_kind == 2) {
            const float c = GAbsR(gx0 * -a.sn[0] + gy0 * a.cs[0]) / (m0 > 1e-12f ? m0 : 1e-12f);
            v = m0 * std::pow(c, a.edge_pow);
        } else {
            v = m0;
            const float h = std::atan2(gy0, gx0) * 0.15915494309189535f + a.hue;
            cr = 0.5f + 0.5f * std::cos(6.28318530717958647692f * h);
            cg = 0.5f + 0.5f * std::cos(6.28318530717958647692f * (h - 0.33333333f));
            cb = 0.5f + 0.5f * std::cos(6.28318530717958647692f * (h - 0.66666667f));
        }
        v = v * a.edge_gain;
        if (a.edge_add) return F4{S0.r + v * cr, S0.g + v * cg, S0.b + v * cb, S0.a};
        return F4{v * cr, v * cg, v * cb, S0.a};
    }
    if (a.mode == kReliefLines) {
        const F4& p = pl.at(x, y);
        const float d = RlClamp01(1.f - RlStraight(ReliefHeight(p), p.a));
        float keep = 1.f;
        const int nl = a.screens < 1 ? 1 : (a.screens > 4 ? 4 : a.screens);
        for (int k = 0; k < nl; ++k) {
            const float q = (-lx * a.sn[k] + ly * a.cs[k]) / a.cell;
            const float n = std::floor(q + 0.5f);
            float f = q - n;
            if (a.stroke_len > 0.f) {
                const uint32_t un = (uint32_t)(int32_t)n, uk = (uint32_t)k;
                const float s = lx * a.cs[k] + ly * a.sn[k];
                const float m = std::floor((s + Hash01(un, uk, a.salt) * a.stroke_len) / a.stroke_len);
                f = f - (Hash01(un, (uint32_t)(int32_t)m, a.salt ^ (0x68E31DA4u + uk)) - 0.5f) * a.jitter;
            }
            const float span = a.hi[k] - a.lo[k] > 1e-4f ? a.hi[k] - a.lo[k] : 1e-4f;
            const float w = RlClamp01((d - a.lo[k]) / span) * a.lw;
            keep = keep * (1.f - RlBand(f < 0.f ? -f : f, 0.5f * w, 0.5f * e));
        }
        keep = keep * (1.f - RlEdge(pl, a, x, y));
        const float cov = 1.f - keep;
        return F4{a.paper[0] + (a.ink[0] - a.paper[0]) * cov, a.paper[1] + (a.ink[1] - a.paper[1]) * cov,
                  a.paper[2] + (a.ink[2] - a.paper[2]) * cov, S0.a};
    }
    if (a.mode == kReliefCartoon) {
        const F4& p = pl.at(x, y);
        const float inv = p.a > 1e-6f ? 1.f / p.a : 0.f;
        float c[3] = {p.r * inv, p.g * inv, p.b * inv};
        if (a.levels >= 2) {
            const float L = (float)(a.levels - 1);
            for (int i = 0; i < 3; ++i) {
                const float v = RlClamp01(c[i]) * L;
                const float fl = std::floor(v);
                c[i] = (fl + RlSmooth(0.5f - 0.5f * a.poster_soft, 0.5f + 0.5f * a.poster_soft, v - fl)) / L;
            }
        }
        const float ec = RlEdge(pl, a, x, y);
        return F4{c[0] + (a.ink[0] - c[0]) * ec, c[1] + (a.ink[1] - c[1]) * ec, c[2] + (a.ink[2] - c[2]) * ec,
                  S0.a};
    }
    if (a.mode == kReliefHalftone) {
        const RlCell c = RlScreen(lx, ly, a.cell, a.cs[0], a.sn[0]);
        const F4 p = pl.sample(x, y, c.ox, c.oy);
        const float d = RlClamp01(1.f - RlStraight(ReliefHeight(p), p.a));
        const float cov = RlDot(c.u, c.v, d, e);
        return F4{a.paper[0] + (a.ink[0] - a.paper[0]) * cov, a.paper[1] + (a.ink[1] - a.paper[1]) * cov,
                  a.paper[2] + (a.ink[2] - a.paper[2]) * cov, S0.a};
    }
    // Color: screen k reads its own cell center; CMY(K) subtractive on paper,
    // or additive RGB dots on black (screens < 0).
    const int ns = a.screens < 0 ? -a.screens : a.screens;
    float cov[4] = {0.f, 0.f, 0.f, 0.f};
    for (int k = 0; k < ns; ++k) {
        const RlCell c = RlScreen(lx, ly, a.cell, a.cs[k], a.sn[k]);
        const F4 p = pl.sample(x, y, c.ox, c.oy);
        const float R = RlClamp01(RlStraight(p.r, p.a)), G = RlClamp01(RlStraight(p.g, p.a));
        const float B = RlClamp01(RlStraight(p.b, p.a));
        float d = 0.f;
        if (a.screens < 0) {
            d = k == 0 ? R : (k == 1 ? G : B);
        } else {
            float kk = 1.f - R;
            kk = kk < 1.f - G ? kk : 1.f - G;
            kk = kk < 1.f - B ? kk : 1.f - B;
            if (ns < 4) kk = 0.f;
            d = k == 0 ? 1.f - R - kk : (k == 1 ? 1.f - G - kk : (k == 2 ? 1.f - B - kk : kk));
        }
        cov[k] = RlDot(c.u, c.v, d, e);
    }
    if (a.screens < 0) return F4{cov[0], cov[1], cov[2], S0.a};
    const float kw = 1.f - cov[3];
    return F4{a.paper[0] * (1.f - cov[0]) * kw, a.paper[1] * (1.f - cov[1]) * kw,
              a.paper[2] * (1.f - cov[2]) * kw, S0.a};
}

// Relief composite for dst (x, y).
template <class P>
F4 ReliefPixel(const ConstView<P>& src, const RlPlane& pl, const ReliefArgs& a, int x, int y) {
    if ((a.mode >= kReliefHalftone && a.mode <= kReliefCartoon) || a.mode >= kReliefEdges)
        return ScreenPixel(src, pl, a, x, y);
    const float sx = a.gx * (ReliefHeight(pl.at(x + 1, y)) - ReliefHeight(pl.at(x - 1, y)));
    const float sy = a.gy * (ReliefHeight(pl.at(x, y + 1)) - ReliefHeight(pl.at(x, y - 1)));
    const float inv = 1.f / std::sqrt(1.f + sx * sx + sy * sy);
    const float nx = -sx * inv, ny = -sy * inv, nz = inv;
    const float ndl = nx * a.lx + ny * a.ly + nz * a.lz;
    const float lam = (ndl > 0.f ? ndl : 0.f) / (a.lz > 0.05f ? a.lz : 0.05f);
    const float shade = a.ambient + (1.f - a.ambient) * lam;
    float spec = 0.f;
    if (a.mode == kReliefShiny || a.mode == kReliefGlass) {
        const float ndh = nx * a.hx + ny * a.hy + nz * a.hz;
        const float sp = std::pow(ndh > 0.f ? ndh : 0.f, a.shin) - a.spec_flat;
        spec = a.ks * (sp > 0.f ? sp : 0.f) / (1.f - a.spec_flat > 1e-6f ? 1.f - a.spec_flat : 1e-6f);
    }
    const int cx = x + a.origin_x, cy = y + a.origin_y;
    const F4 S0 = RlTap(src, cx, cy, WarpEdge::Hold);
    F4 S = S0;
    if (a.mode == kReliefDistort) {
        S = RlSampleRel(src, cx, cy, a.disp * nx, a.disp * ny, WarpEdge::Hold);
    } else if (a.mode == kReliefGlass) {
        const float dr = a.disp * a.kr, dg = a.disp * a.kg, db = a.disp * a.kb;
        const F4 R = RlSampleRel(src, cx, cy, dr * nx, dr * ny, WarpEdge::Hold);
        const F4 G = RlSampleRel(src, cx, cy, dg * nx, dg * ny, WarpEdge::Hold);
        const F4 B = RlSampleRel(src, cx, cy, db * nx, db * ny, WarpEdge::Hold);
        S = F4{R.r, G.g, B.b, G.a};
    } else if (a.mode == kReliefChroma) {
        // Luma from the pixel itself; Cb and Cr from their own lens offsets.
        const float db = a.disp * a.kb, dr = a.disp * a.kr;
        const F4 B = RlSampleRel(src, cx, cy, db * nx, db * ny, WarpEdge::Hold);
        const F4 R = RlSampleRel(src, cx, cy, dr * nx, dr * ny, WarpEdge::Hold);
        const float yy = 0.2126f * S0.r + 0.7152f * S0.g + 0.0722f * S0.b;
        const float cb = (B.b - (0.2126f * B.r + 0.7152f * B.g + 0.0722f * B.b)) / 1.8556f;
        const float cr = (R.r - (0.2126f * R.r + 0.7152f * R.g + 0.0722f * R.b)) / 1.5748f;
        const float rr = yy + 1.5748f * cr, bb = yy + 1.8556f * cb;
        S = F4{rr, (yy - 0.2126f * rr - 0.0722f * bb) / 0.7152f, bb, S0.a};
    } else if (a.mode == kReliefLensBlur) {
        // Premultiplied average of samples from -D to +D along the tilt.
        const int ns = a.samples < 2 ? 2 : a.samples;
        float pr = 0.f, pg = 0.f, pb = 0.f, pa = 0.f;
        for (int i = 0; i < ns; ++i) {
            const float t = ((float)i / (float)(ns - 1) * 2.f - 1.f) * a.disp;
            const F4 c = RlSampleRel(src, cx, cy, t * nx, t * ny, WarpEdge::Hold);
            pr += c.r * c.a;
            pg += c.g * c.a;
            pb += c.b * c.a;
            pa += c.a;
        }
        const float inv = pa > 1e-9f ? 1.f / pa : 0.f;
        S = F4{pr * inv, pg * inv, pb * inv, pa / (float)ns};
    }
    if (a.gray) {
        const float v = 0.5f * shade + spec;
        return F4{v, v, v, S0.a};
    }
    return F4{S.r * shade + spec * a.sr, S.g * shade + spec * a.sg, S.b * shade + spec * a.sb, S.a};
}

}  // namespace

template <class P>
void ReliefRender(const ConstView<P>& src, const ConstView<P>& bumps, const View<P>& dst,
                  const ReliefArgs& a) {
    const ConstView<P>& b = a.has_bumps ? bumps : src;
    const int ox = a.has_bumps ? a.origin2_x : a.origin_x, oy = a.has_bumps ? a.origin2_y : a.origin_y;
    const int bd = a.bd < 1 ? 1 : a.bd;
    const int pw = dst.w + 2 * bd, ph = dst.h + 2 * bd, ih = ph + 2 * a.r;
    std::vector<F4> inter((size_t)pw * ih), hp((size_t)pw * ph);
    const float lx0 = a.layer_x0 - (float)ox, ly0 = a.layer_y0 - (float)oy;
    for (int y = 0; y < ih; ++y)
        for (int x = 0; x < pw; ++x)
            inter[(size_t)y * pw + x] = ReliefH(b, x - bd + ox, y - bd - a.r + oy, a.r, a.wx, a.range, a, lx0, ly0);
    for (int y = 0; y < ph; ++y)
        for (int x = 0; x < pw; ++x) {
            const F4& c0 = inter[(size_t)(y + a.r) * pw + x];
            float sr = 0.f, sg = 0.f, sb = 0.f, sa = 0.f, ws = 0.f;
            for (int k = -a.r; k <= a.r; ++k) {
                const F4& c = inter[(size_t)(y + a.r + k) * pw + x];
                const float wk = GatherBlurWeight(k, a.wy, 1) * RlRange(c.r - c0.r, c.g - c0.g, c.b - c0.b, c.a - c0.a, a.range);
                sr += wk * c.r;
                sg += wk * c.g;
                sb += wk * c.b;
                sa += wk * c.a;
                ws += wk;
            }
            const float inv = ws > 0.f ? 1.f / ws : 0.f;
            hp[(size_t)y * pw + x] = F4{sr * inv, sg * inv, sb * inv, sa * inv};
        }
    RlPlane pl{hp.data(), pw, ph, bd};
    ReliefArgs aa = a;
    aa.bd = bd;
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) dst.at(x, y) = Traits<P>::store(ReliefPixel(src, pl, aa, x, y));
}

template void ReliefRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const ReliefArgs&);
template void ReliefRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&,
                                 const ReliefArgs&);
template void ReliefRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const ReliefArgs&);

}  // namespace mrd
