// mrd_core: hotspot finder (T2-17's analysis pass) — the brightest spot of a
// layer, for effects that track a light (the tracking lens flare).
//
//   L(i, j) = the premultiplied luma averaged over a (2 box + 1)^2 window at
//             grid point (i, j) of a gx x gy grid over the layer (layer px,
//             integer positions; taps outside the view read 0)
//   max     = the first maximum in scan order (j, then i)
//   spot    = the centroid of the grid points within 2 cells of it, weighted
//             by (L - Lmax / 2)+ (pixel centers), and Lmax
// Layer-anchored and computed on the whole layer (hosts pad globally), so it
// never depends on the ROI. Sums run in a fixed order; GPU mirror:
// core/kernels/mrd_hotspot_device.h (one thread -> a 1 x 1 world (x, y, Lmax)).
#pragma once

#include "mrd/gather.h"
#include "mrd/image.h"

namespace mrd {

inline constexpr int kHotspotMaxGrid = 48;
inline constexpr int kHotspotMaxBox = 4;

struct HotspotArgs {
    int lw = 1, lh = 1;    // layer size (render px)
    int gx = 32, gy = 24;  // sample grid
    int box = 1;           // window radius (render px)
    int cx0 = 0, cy0 = 0;  // layer coords of the view's (0,0)
};

inline int HotspotGridPos(int i, int g, int len) { return ((2 * i + 1) * len) / (2 * g); }

template <class P>
float HotspotLuma(const ConstView<P>& v, const HotspotArgs& a, int i, int j);

// (x, y) in layer px and Lmax; no light at all (Lmax 0): the layer center.
template <class P>
void FindHotspot(const ConstView<P>& v, const HotspotArgs& a, float* x, float* y, float* lmax);

// Up to n (<= kHotspotMaxSpots) spots, brightest first (so their Lmax never rises): each is found as
// above among the grid points more than `sep` cells (Chebyshev, grid units)
// from every spot already found. Spot 0 always exists (FindHotspot's
// answer, the layer center when dark); later ones only while a remaining
// grid point is brighter than 0. Returns the count.
inline constexpr int kHotspotMaxSpots = 6;
template <class P>
int FindHotspots(const ConstView<P>& v, const HotspotArgs& a, int n, int sep, float* x, float* y, float* lmax);

// Flare brightness factor for a hotspot of luma l: smoothstep over
// [minb, minb + 0.1] (minb <= 0: always 1).
inline float HotspotFade(float l, float minb) {
    if (minb <= 0.f) return 1.f;
    float t = (l - minb) / 0.1f;
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

// Several flares (a gather light op, e.g. op 15) at once: flare k's light
// position (p[0], p[1]) = (x[k] + ox, y[k] + oy) and brightness p[4] x
// fade[k], each evaluated light-only (p[28] = 1) and summed premultiplied,
// then laid over the source (or alone). The hotspot flare passes fade[k] =
// HotspotFade(L_k) x (L_k / L_0)^2. GPU: MrdGatherTrackedMulti.
template <class P>
void TrackedFlaresRender(const ConstView<P>& src, const View<P>& dst, const GatherArgs& base, int n, const float* x,
                         const float* y, const float* fade, float ox, float oy, bool only);

}  // namespace mrd
