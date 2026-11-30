// mrd_core: the motion-transition engine (see mrd/motion.h). The GPU mirror
// (core/kernels/mrd_motion_device.h + the MrdMotion kernel body in each
// motion effect's .kernel) follows MotionPixel statement for statement.
#include "mrd/motion.h"

#include <cmath>

#include "mrd/noise.h"
#include "mrd/warp.h"

namespace mrd {
namespace {

// Coverage of the card rect [0, lw] x [0, lh] at output point (lx, ly) under
// the inverse map m: distance to the nearest rect edge in OUTPUT px (side
// distance / |gradient| of that side coordinate), as a one-pixel ramp.
float MoCov(float m0, float m1, float m2, float m3, float m4, float m5, float m6, float m7, float m8,
            float lx, float ly, float lw, float lh) {
    const float w = m6 * lx + m7 * ly + m8;
    if (w <= 1e-6f) return 0.f;  // behind the camera
    const float iw = 1.f / w;
    const float sx = (m0 * lx + m1 * ly + m2) * iw;
    const float sy = (m3 * lx + m4 * ly + m5) * iw;
    const float ax = m0 - sx * m6, ay = m1 - sx * m7;
    const float bx = m3 - sy * m6, by = m4 - sy * m7;
    const float gx = std::sqrt(ax * ax + ay * ay) * iw;
    const float gy = std::sqrt(bx * bx + by * by) * iw;
    const float ex = (sx < lw - sx ? sx : lw - sx) / (gx > 1e-6f ? gx : 1e-6f);
    const float ey = (sy < lh - sy ? sy : lh - sy) / (gy > 1e-6f ? gy : 1e-6f);
    const float d = (ex < ey ? ex : ey) + 0.5f;
    return d < 0.f ? 0.f : (d > 1.f ? 1.f : d);
}

// One card tap, premultiplied (color x alpha x coverage).
template <class P>
F4 MoTap(const ConstView<P>& s, float x0, float y0, float m0, float m1, float m2, float m3, float m4,
         float m5, float m6, float m7, float m8, float lx, float ly, float lw, float lh) {
    const float cov = MoCov(m0, m1, m2, m3, m4, m5, m6, m7, m8, lx, ly, lw, lh);
    if (cov <= 0.f) return F4{};
    const float iw = 1.f / (m6 * lx + m7 * ly + m8);
    const float sx = (m0 * lx + m1 * ly + m2) * iw;
    const float sy = (m3 * lx + m4 * ly + m5) * iw;
    const F4 c = WarpSample(s, sx - x0, sy - y0, WarpEdge::Hold);
    const float k = c.a * cov;
    return F4{c.r * k, c.g * k, c.b * k, k};
}

// A tap with the optional RGB split (R at +split, B at -split; alpha = max).
template <class P>
F4 MoSplitTap(const ConstView<P>& s, float x0, float y0, const float* m, float lx, float ly,
              const MotionArgs& a) {
    const F4 g = MoTap(s, x0, y0, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], lx, ly, a.lw, a.lh);
    if (a.split_x == 0.f && a.split_y == 0.f) return g;
    const F4 r = MoTap(s, x0, y0, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], lx + a.split_x,
                       ly + a.split_y, a.lw, a.lh);
    const F4 b = MoTap(s, x0, y0, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], lx - a.split_x,
                       ly - a.split_y, a.lw, a.lh);
    float al = g.a > r.a ? g.a : r.a;
    al = al > b.a ? al : b.a;
    return F4{r.r, g.g, b.b, al};
}

// Parallax strips (mode 3): A as the base, three strip layers composited far
// to near (premultiplied, strip coverage over).
template <class P>
F4 MoParallax(const ConstView<P>& A, const ConstView<P>& B, const MotionArgs& a, const F4& da, float lx, float ly,
              float xa0, float ya0, float xb0, float yb0) {
    const float* p = a.p;
    float o[4] = {da.r * da.a, da.g * da.a, da.b * da.a, da.a};
    const float nx = -p[1], ny = p[0];
    for (int l = 0; l < 3; ++l) {
        const float pitch = p[2] * (0.6f + 0.2f * (float)l);
        const float drift = p[6] * (0.5f + 0.5f * (float)l);
        const float wv = (lx - p[3]) * nx + (ly - p[4]) * ny + drift;
        const float kf = std::floor(wv / pitch);
        const uint32_t uk = (uint32_t)(int32_t)kf;
        const uint32_t ls = a.salt + (uint32_t)l * 0x9E3779B9u;
        const float wc = (kf + 0.5f) * pitch;
        const float lc = wv - wc;
        const float g = MotionEase(2, (p[5] - Hash01(uk, 3u, ls) * p[11]) / (1.f - p[11]));
        float hw, keep;
        if (a.i[0] == 1) {
            hw = (0.5f * pitch + 1.f) * g;
            keep = 1.f - g;
        } else {
            hw = Hash01(uk, 1u, ls) < p[10] ? 0.5f * pitch * (0.35f + 0.65f * Hash01(uk, 2u, ls)) * p[9] * g : 0.f;
            keep = 1.f;
        }
        const float al = lc < 0.f ? -lc : lc;
        float cov = hw - al + 0.5f;
        cov = cov < 0.f ? 0.f : (cov > 1.f ? 1.f : cov);
        cov = cov * (2.f * hw < 1.f ? 2.f * hw : 1.f);
        if (cov <= 0.f) continue;
        const float sOff = p[7] * (0.4f + 0.3f * (float)l) * (2.f * Hash01(uk, 4u, ls) - 1.f) * keep;
        const float bend = p[8] * (0.6f + 0.2f * (float)l) * keep;
        // Sample point: L + dir x sOff - n x bend x (n.(L - C) + drift - wc).
        const float cc = -nx * p[3] - ny * p[4] + drift - wc;
        const float m[9] = {1.f - bend * nx * nx, -bend * nx * ny, p[0] * sOff - bend * nx * cc,
                            -bend * ny * nx, 1.f - bend * ny * ny, p[1] * sOff - bend * ny * cc,
                            0.f, 0.f, 1.f};
        F4 tap;
        if (a.i[0] == 1) {
            tap = B.w > 0 ? MoTap(B, xb0, yb0, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], lx, ly, a.lw, a.lh)
                          : F4{};
        } else {
            tap = MoTap(A, xa0, ya0, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], lx, ly, a.lw, a.lh);
        }
        const float ed = hw - al;
        const float hl = p[12] * keep * std::exp(-0.5f * ed * ed) * tap.a;
        o[0] = (tap.r + hl) * cov + o[0] * (1.f - cov);
        o[1] = (tap.g + hl) * cov + o[1] * (1.f - cov);
        o[2] = (tap.b + hl) * cov + o[2] * (1.f - cov);
        o[3] = tap.a * cov + o[3] * (1.f - cov);
    }
    if (o[3] <= 1e-9f) return F4{};
    const float r = 1.f / o[3];
    return F4{o[0] * r, o[1] * r, o[2] * r, o[3] < 1.f ? o[3] : 1.f};
}

template <class P>
F4 MotionPixel(const ConstView<P>& A, const ConstView<P>& B, const MotionArgs& a, int x, int y) {
    const int ax = x + a.origin_x, ay = y + a.origin_y;
    const int bx = x + a.origin2_x, by = y + a.origin2_y;
    const bool inA = ax >= 0 && ay >= 0 && ax < A.w && ay < A.h;
    const bool inB = B.w > 0 && bx >= 0 && by >= 0 && bx < B.w && by < B.h;
    const F4 da = inA ? Traits<P>::load(A.at(ax, ay)) : F4{};
    const F4 db = inB ? Traits<P>::load(B.at(bx, by)) : F4{};
    if (a.comp == kMoCopyA) return da;
    if (a.comp == kMoCopyB) return db;
    if (a.comp == kMoColor) return F4{a.p[0], a.p[1], a.p[2], 1.f};
    if (a.comp == kMoInvertA) return F4{1.f - da.r, 1.f - da.g, 1.f - da.b, da.a};
    if (a.comp == kMoInvertB) return F4{1.f - db.r, 1.f - db.g, 1.f - db.b, db.a};
    const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
    const float xa0 = a.layer_x0 - (float)a.origin_x, ya0 = a.layer_y0 - (float)a.origin_y;
    const float xb0 = a.layer_x0 - (float)a.origin2_x, yb0 = a.layer_y0 - (float)a.origin2_y;
    if (a.mode == kMoParallax) return MoParallax(A, B, a, da, lx, ly, xa0, ya0, xb0, yb0);
    const bool sa = (a.statics & 1) != 0, sb = (a.statics & 2) != 0 || a.mode == kMoStrips;
    float pa[4] = {0.f, 0.f, 0.f, 0.f}, pb[4] = {0.f, 0.f, 0.f, 0.f};
    float ca = 0.f, cb = 0.f;  // card coverage (for the card-over comps)
    const int n = a.samples < 1 ? 1 : (a.samples > kMotionMaxSamples ? kMotionMaxSamples : a.samples);
    // Stratified shutter taps, jittered per pixel (hashed from the layer
    // position, so ROI-independent): noise instead of stepped ghost copies.
    const float jit = n > 1 ? Hash01((uint32_t)(int32_t)std::floor(lx), (uint32_t)(int32_t)std::floor(ly), 0x1B873593u)
                            : 0.5f;
    for (int j = 0; j < n; ++j) {
        const float t = ((float)j + jit) / (float)n;
        float m[9], q[9];
        if (a.mode == kMoStrips) {
            const float u = a.p[5] + a.p[6] * (2.f * t - 1.f);
            const float off = MotionStripOffset(lx, ly, u, a);
            m[0] = 1.f; m[1] = 0.f; m[2] = -off * a.p[0];
            m[3] = 0.f; m[4] = 1.f; m[5] = -off * a.p[1];
            m[6] = 0.f; m[7] = 0.f; m[8] = 1.f;
            for (int i = 0; i < 9; ++i) q[i] = m[i];
        } else {
            const float kf = t * (float)(kMotionKeys - 1);
            int k = (int)kf;
            if (k > kMotionKeys - 2) k = kMotionKeys - 2;
            const float f = kf - (float)k;
            for (int i = 0; i < 9; ++i) {
                m[i] = a.key[0][k][i] + (a.key[0][k + 1][i] - a.key[0][k][i]) * f;
                q[i] = a.key[1][k][i] + (a.key[1][k + 1][i] - a.key[1][k][i]) * f;
            }
        }
        if (!sa) {
            const F4 c = MoSplitTap(A, xa0, ya0, m, lx, ly, a);
            pa[0] += c.r;
            pa[1] += c.g;
            pa[2] += c.b;
            pa[3] += c.a;
            ca += MoCov(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], lx, ly, a.lw, a.lh);
        }
        if (!sb && B.w > 0) {
            const F4 c = MoSplitTap(B, xb0, yb0, q, lx, ly, a);
            pb[0] += c.r;
            pb[1] += c.g;
            pb[2] += c.b;
            pb[3] += c.a;
            cb += MoCov(q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8], lx, ly, a.lw, a.lh);
        }
    }
    const float inv = 1.f / (float)n;
    if (sa) {
        pa[0] = da.r * da.a;
        pa[1] = da.g * da.a;
        pa[2] = da.b * da.a;
        pa[3] = da.a;
        ca = inA ? 1.f : 0.f;
    } else {
        for (int c = 0; c < 4; ++c) pa[c] *= inv;
        ca *= inv;
    }
    if (sb) {
        pb[0] = db.r * db.a;
        pb[1] = db.g * db.a;
        pb[2] = db.b * db.a;
        pb[3] = db.a;
        cb = inB ? 1.f : 0.f;
    } else {
        for (int c = 0; c < 4; ++c) pb[c] *= inv;
        cb *= inv;
    }
    float o[4];
    if (a.comp == kMoCardA) {
        for (int c = 0; c < 4; ++c) o[c] = pa[c] + pb[c] * (1.f - ca);
    } else if (a.comp == kMoCardB) {
        for (int c = 0; c < 4; ++c) o[c] = pb[c] + pa[c] * (1.f - cb);
    } else if (a.comp == kMoDissolve) {
        for (int c = 0; c < 4; ++c) o[c] = pa[c] * (1.f - a.mix) + pb[c] * a.mix;
    } else {
        for (int c = 0; c < 4; ++c) o[c] = pa[c] + pb[c];
    }
    if (o[3] <= 1e-9f) return F4{};
    const float r = 1.f / o[3];
    return F4{o[0] * r, o[1] * r, o[2] * r, o[3] < 1.f ? o[3] : 1.f};
}

}  // namespace

float MotionStripOffset(float lx, float ly, float u, const MotionArgs& a) {
    const float* p = a.p;
    const float perp = (lx - p[3]) * (-p[1]) + (ly - p[4]) * p[0];
    const float kf = std::floor(perp / p[2]);
    const int k = (int)kf;
    float q = (kf - p[9]) / (p[10] > 1.f ? p[10] : 1.f);
    q = q < 0.f ? 0.f : (q > 1.f ? 1.f : q);
    float r = q;
    if (a.i[0] == 2) r = 1.f - q;
    else if (a.i[0] == 3) r = std::fabs(2.f * q - 1.f);
    else if (a.i[0] == 4) r = 1.f - std::fabs(2.f * q - 1.f);
    else if (a.i[0] == 5) r = Hash01((uint32_t)k, a.salt, 0x68E31DA4u);
    const float e = MotionEase(a.ease, (u - r * p[7]) / (1.f - p[7]));
    float sg = 1.f;
    if (a.i[1] == 2) sg = (k & 1) != 0 ? -1.f : 1.f;
    else if (a.i[1] == 3) sg = Hash01((uint32_t)k, a.salt, 0x2C1B3C6Du) < 0.5f ? -1.f : 1.f;
    return sg * e * p[8];
}

template <class P>
void MotionRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst, const MotionArgs& args) {
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) dst.at(x, y) = Traits<P>::store(MotionPixel(a, b, args, x, y));
}

template void MotionRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const MotionArgs&);
template void MotionRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&, const MotionArgs&);
template void MotionRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const MotionArgs&);

}  // namespace mrd
