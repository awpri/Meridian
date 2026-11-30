// mrd_core: kaleidoscopes (T3-29..34) and fly's-eye tilings (T3-35..37) —
// one fold core + one cell core on the warp engine (mrd/warp.h).
//
// Kaleidoscope map, per output point p (layer px):
//   q  = Rot(-mirror) * (p - center) / size       (pattern space, tile units)
//   q' = fold(q)                                   (into the fundamental domain)
//   d' = Rot(mirror) * q' * size                   (back to layer offsets)
//   s  = source_center + Inside * d'               (Inside = rot/zoom of the
//                                                   source before reflection)
// Folds: 1 squares (mirrors on a square grid), 2 diamonds (the square grid at
// 45 deg), 3 octagons (p4m: squares + diagonal mirrors -> 1/8 right
// triangles), 4 triangles (p3m1: equilateral mirrors; hex-lattice reduction
// then a 60-degree angular fold), 5 radial (N-slice mirror wedge), 6 polar
// (angle repeats + radial mirror bands, a reflecting cylinder).
//
// Fly's eye: the plane is cut into cells (1 rect, 2 hex, 3 circles); each
// cell is a small lens: s = mix(source_center, cell_center, follow) +
// (p - cell_center) * inv_zoom. follow = 1 magnifies what lies under each
// lens; follow = 0 repeats the same view in every cell. Circles outside their
// radius show the plain source or nothing (kWarpOutside).
// GPU mirror: core/kernels/mrd_kaleido_device.h.
#pragma once
#include <cmath>

#include "mrd/warp.h"

namespace mrd {

struct KaleidoArgs {
    WarpCommon c;
    int mode = 1;
    float cx = 0.f, cy = 0.f;          // pattern center (layer px)
    float size = 100.f;                // tile size / radius (render px)
    float mcos = 1.f, msin = 0.f;      // mirror rotation
    float slices = 6.f;                // radial slices / polar repeats
    float in_x = 0.f, in_y = 0.f;      // source center (layer px)
    float m00 = 1.f, m01 = 0.f, m10 = 0.f, m11 = 1.f;  // inside transform
    float fw = 100.f, fh = 100.f;      // frame (polar mode)
};

// Mirror fold onto [-0.5, 0.5] (identity inside, reflections at +-0.5).
inline float KaleidoFold(float x) {
    const float m = x + 0.5f - 2.f * std::floor((x + 0.5f) * 0.5f);  // mod(x + 0.5, 2)
    const float t = m - 1.f;
    return 0.5f - (t < 0.f ? -t : t);
}

constexpr float kKaleidoSqrt3 = 1.73205080756887729f;
constexpr float kKaleidoPi = 3.14159265358979324f;

inline void MapKaleido(const KaleidoArgs& a, float lx, float ly, float* sx, float* sy) {
    const float dx = lx - a.cx, dy = ly - a.cy;
    float qx = (a.mcos * dx + a.msin * dy) / a.size;
    float qy = (-a.msin * dx + a.mcos * dy) / a.size;
    float ox, oy;  // folded point, pattern space
    if (a.mode == 6) {
        // Polar: angle repeats, radial mirror bands -> frame-relative offsets.
        const float r = std::sqrt(qx * qx + qy * qy);
        const float th = std::atan2(qx, -qy);
        float u = th / (2.f * kKaleidoPi) * a.slices;
        u = u - std::floor(u);
        const float v = 0.5f - KaleidoFold(r - 0.5f);  // 1 at center, 0 at r = size, mirrored each unit
        const float fxo = (u - 0.5f) * a.fw, fyo = (v - 0.5f) * a.fh;
        *sx = a.in_x + a.m00 * fxo + a.m01 * fyo;
        *sy = a.in_y + a.m10 * fxo + a.m11 * fyo;
        return;
    }
    if (a.mode == 5) {
        // Radial: fold the angle into one mirrored wedge of pi/slices.
        const float r = std::sqrt(qx * qx + qy * qy);
        const float w = kKaleidoPi / a.slices;
        float th = std::atan2(qy, qx);
        th = th < 0.f ? th + 2.f * kKaleidoPi : th;
        const float k = std::floor(th / w);
        float ph = th - k * w;
        const float kh = k * 0.5f;
        if (kh != std::floor(kh)) ph = w - ph;  // odd wedge: mirrored
        ox = r * std::cos(ph);
        oy = r * std::sin(ph);
    } else if (a.mode == 4) {
        // Triangles (p3m1): nearest hex-lattice vertex (t1 = (1.5, sqrt3/2),
        // t2 = (0, sqrt3)), then fold the angle into [0, 60] degrees.
        const float af = qx / 1.5f;
        const float bf = (qy - af * (kKaleidoSqrt3 * 0.5f)) / kKaleidoSqrt3;
        const float a0 = std::floor(af), b0 = std::floor(bf);
        float best = 1e30f, lx0 = 0.f, ly0 = 0.f;
        for (int j = 0; j < 2; ++j) {
            for (int i = 0; i < 2; ++i) {
                const float la = a0 + (float)i, lb = b0 + (float)j;
                const float px = la * 1.5f;
                const float py = la * (kKaleidoSqrt3 * 0.5f) + lb * kKaleidoSqrt3;
                const float ex = qx - px, ey = qy - py;
                const float d2 = ex * ex + ey * ey;
                if (d2 < best) {
                    best = d2;
                    lx0 = px;
                    ly0 = py;
                }
            }
        }
        const float ex = qx - lx0, ey = qy - ly0;
        const float r = std::sqrt(best);
        const float w = kKaleidoPi / 3.f;
        float th = std::atan2(ey, ex);
        th = th < 0.f ? th + 2.f * kKaleidoPi : th;
        const float k = std::floor(th / w);
        float ph = th - k * w;
        const float kh = k * 0.5f;
        if (kh != std::floor(kh)) ph = w - ph;
        // Fundamental triangle (vertex at the origin, edge on +x): center it.
        ox = r * std::cos(ph) - 0.5f;
        oy = r * std::sin(ph) - kKaleidoSqrt3 / 6.f;
    } else {
        if (a.mode == 2) {  // diamonds: the square fold in a 45-degree frame
            const float h = 0.70710678118654752f;
            const float ux = (qx + qy) * h, uy = (qy - qx) * h;
            const float fx = KaleidoFold(ux), fy = KaleidoFold(uy);
            ox = (fx - fy) * h;
            oy = (fx + fy) * h;
        } else {
            ox = KaleidoFold(qx);
            oy = KaleidoFold(qy);
            if (a.mode == 3) {  // octagons: extra diagonal mirrors
                const float ax = ox < 0.f ? -ox : ox, ay = oy < 0.f ? -oy : oy;
                ox = ax > ay ? ax : ay;
                oy = ax > ay ? ay : ax;
            }
        }
    }
    const float bx = (a.mcos * ox - a.msin * oy) * a.size;
    const float by = (a.msin * ox + a.mcos * oy) * a.size;
    *sx = a.in_x + a.m00 * bx + a.m01 * by;
    *sy = a.in_y + a.m10 * bx + a.m11 * by;
}

struct FlyEyeArgs {
    WarpCommon c;
    int mode = 1;                      // 1 rect, 2 hex, 3 circles
    float cx = 0.f, cy = 0.f;          // grid origin (layer px)
    float cw = 60.f, ch = 60.f;        // cell size (render px); hex/circles use cw
    float inv_zoom = 0.66f;
    float follow = 1.f;
    float in_x = 0.f, in_y = 0.f;      // source center (follow = 0 view)
    float radius = 0.5f;               // circles: radius as a fraction of cw
    int background = 1;                // circles: 1 transparent, 2 source
};

inline void MapFlyEye(const FlyEyeArgs& a, float lx, float ly, float* sx, float* sy) {
    const float dx = lx - a.cx, dy = ly - a.cy;
    float ccx, ccy;  // cell center, relative to the grid origin
    if (a.mode == 1) {
        ccx = (std::floor(dx / a.cw) + 0.5f) * a.cw;
        ccy = (std::floor(dy / a.ch) + 0.5f) * a.ch;
    } else {
        // Hex lattice of cell centers, spacing cw: t1 = (cw, 0),
        // t2 = (cw/2, cw*sqrt3/2); nearest of the containing cell's corners.
        const float s = a.cw;
        const float bf = dy / (s * kKaleidoSqrt3 * 0.5f);
        const float af = (dx - bf * s * 0.5f) / s;
        const float a0 = std::floor(af), b0 = std::floor(bf);
        float best = 1e30f;
        ccx = 0.f;
        ccy = 0.f;
        for (int j = 0; j < 2; ++j) {
            for (int i = 0; i < 2; ++i) {
                const float la = a0 + (float)i, lb = b0 + (float)j;
                const float px = la * s + lb * s * 0.5f;
                const float py = lb * s * kKaleidoSqrt3 * 0.5f;
                const float ex = dx - px, ey = dy - py;
                const float d2 = ex * ex + ey * ey;
                if (d2 < best) {
                    best = d2;
                    ccx = px;
                    ccy = py;
                }
            }
        }
        if (a.mode == 3 && best > (a.radius * s) * (a.radius * s)) {
            if (a.background == 2) {
                *sx = lx;
                *sy = ly;
            } else {
                *sx = kWarpOutside;
                *sy = kWarpOutside;
            }
            return;
        }
    }
    const float ex = dx - ccx, ey = dy - ccy;
    const float bx = a.in_x + (a.cx + ccx - a.in_x) * a.follow;
    const float by = a.in_y + (a.cy + ccy - a.in_y) * a.follow;
    *sx = bx + ex * a.inv_zoom;
    *sy = by + ey * a.inv_zoom;
}

template <class P>
void KaleidoRender(const ConstView<P>& src, const View<P>& dst, const KaleidoArgs& args);
template <class P>
void FlyEyeRender(const ConstView<P>& src, const View<P>& dst, const FlyEyeArgs& args);

}  // namespace mrd
