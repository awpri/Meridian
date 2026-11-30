// mrd_core: warp / remap engine (INF-02 samplers + remap) — the Tier-3
// distort family's shared machinery.
//
//   dst(x, y) = sample(src, map(layer point of dst pixel center))
//
// Every warp is one INVERSE map function (output layer point -> source layer
// point, render px). The engine owns sampling and edges:
//   * bilinear, PREMULTIPLIED (transparent neighbors never bleed color);
//     a sample landing exactly on a pixel center returns that pixel
//     bit-exactly (identity maps are exact);
//   * edges vs the checked-out source (hosts pad so that this is the layer
//     frame whenever it matters — see aegl/warp_effect.h): Transparent,
//     Repeat (tile), Mirror, Hold (clamp);
//   * optional 2x2 supersampling (antialiasing for minifying warps), averaged
//     premultiplied.
// GPU mirror: core/kernels/mrd_warp_device.h (MrdWarpSample / MRD_WARP_*).
#pragma once
#include <cmath>

#include "mrd/image.h"

namespace mrd {

enum class WarpEdge : int { Transparent = 1, Repeat = 2, Mirror = 3, Hold = 4 };  // UI order

struct WarpCommon {
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0) (render px)
    float src_x0 = 0.f, src_y0 = 0.f;      // layer coords of src(0,0)
    WarpEdge edge = WarpEdge::Transparent;
    int ss = 1;                            // samples per axis: 1 or 2
};

// Wraps a tap index into [0, n) per edge policy; returns -1 = transparent.
inline int WarpTap(int i, int n, WarpEdge e) {
    if (i >= 0 && i < n) return i;
    switch (e) {
        case WarpEdge::Repeat: {
            const int m = i % n;
            return m < 0 ? m + n : m;
        }
        case WarpEdge::Mirror: {
            const int p = 2 * n;
            int m = i % p;
            if (m < 0) m += p;
            return m < n ? m : p - 1 - m;
        }
        case WarpEdge::Hold:
            return i < 0 ? 0 : n - 1;
        default:
            return -1;
    }
}

// Premultiplied bilinear sample at SOURCE-LOCAL continuous coords (pixel
// centers at i + 0.5). Mirrored tap-for-tap by MrdWarpSample.
// A map may return sx >= kWarpOutside to mean "transparent here" regardless
// of the edge policy (finite on purpose: Metal fast-math may drop NaN/Inf
// compares).
constexpr float kWarpOutside = 1.0e30f;

template <class P>
F4 WarpSample(const ConstView<P>& src, float sx, float sy, WarpEdge e) {
    if (sx >= 1.0e29f) return F4{};
    const float fx = sx - 0.5f, fy = sy - 0.5f;
    const float x0f = std::floor(fx), y0f = std::floor(fy);
    const float tx = fx - x0f, ty = fy - y0f;
    const int x0 = (int)x0f, y0 = (int)y0f;
    if (tx == 0.f && ty == 0.f) {  // exact pixel center: bit-exact copy
        const int ix = WarpTap(x0, src.w, e), iy = WarpTap(y0, src.h, e);
        if (ix < 0 || iy < 0) return F4{};
        return Traits<P>::load(src.at(ix, iy));
    }
    const int ix0 = WarpTap(x0, src.w, e), ix1 = WarpTap(x0 + 1, src.w, e);
    const int iy0 = WarpTap(y0, src.h, e), iy1 = WarpTap(y0 + 1, src.h, e);
    float pr = 0.f, pg = 0.f, pb = 0.f, pa = 0.f;
    const int xs[2] = {ix0, ix1}, ys[2] = {iy0, iy1};
    const float wx[2] = {1.f - tx, tx}, wy[2] = {1.f - ty, ty};
    for (int j = 0; j < 2; ++j) {
        for (int i = 0; i < 2; ++i) {
            if (xs[i] < 0 || ys[j] < 0) continue;
            const F4 c = Traits<P>::load(src.at(xs[i], ys[j]));
            const float w = wx[i] * wy[j];
            const float wa = w * c.a;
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

// Sub-sample offsets (render px) for ss = 2, in accumulation order.
inline float WarpSsOffset(int k, bool y_axis) {
    return ((y_axis ? (k >> 1) : (k & 1)) != 0) ? 0.25f : -0.25f;
}

// The engine loop: map(lx, ly, &sx, &sy) in LAYER coords.
template <class P, class MapFn>
void WarpBody(const ConstView<P>& src, const View<P>& dst, const WarpCommon& c, MapFn map) {
    const int n = c.ss > 1 ? 4 : 1;
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            F4 out;
            if (n == 1) {
                float sx, sy;
                map(c.layer_x0 + (float)x + 0.5f, c.layer_y0 + (float)y + 0.5f, &sx, &sy);
                out = WarpSample(src, sx - c.src_x0, sy - c.src_y0, c.edge);
            } else {
                float pr = 0.f, pg = 0.f, pb = 0.f, pa = 0.f;
                for (int k = 0; k < n; ++k) {
                    float sx, sy;
                    map(c.layer_x0 + (float)x + 0.5f + WarpSsOffset(k, false),
                        c.layer_y0 + (float)y + 0.5f + WarpSsOffset(k, true), &sx, &sy);
                    const F4 s = WarpSample(src, sx - c.src_x0, sy - c.src_y0, c.edge);
                    pr += s.r * s.a;
                    pg += s.g * s.a;
                    pb += s.b * s.a;
                    pa += s.a;
                }
                const float a = pa * 0.25f;
                const float inv = a > 1e-9f ? 1.f / pa : 0.f;
                out = F4{pr * inv, pg * inv, pb * inv, a};
            }
            dst.at(x, y) = Traits<P>::store(out);
        }
    }
}

}  // namespace mrd
