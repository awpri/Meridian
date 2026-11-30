// mrd_core: the glow-family engine (Tier-2 glow variants).
//
//   E  = extract(src)                  op-coded, may read a 3x3 neighborhood;
//                                      premultiplied glow color + coverage
//   G  = sum_s g_s * blur_s(E)         up to 4 separable scales, per-slot widths,
//                                      signed weights (DoG rings, multi-scale)
//   out = composite(src, max(G, 0))    op-coded (add, screen, darken, orthicon,
//                                      rainbow, aura lines, distance glow)
//
// Transparent edges throughout: glows grow past the layer (bounds-growing
// archetype; pad = the largest scale's support + 1 for the 3x3 extract).
// Straight in / straight out, premultiplied inside. Blur weights are the blur
// module's (mrd::BlurWeight semantics), normalized per tap set.
// GPU mirror: core/kernels/mrd_glowfx_device.h (+ the chanblur H pass).
#pragma once
#include <cmath>
#include <cstdint>

#include "mrd/image.h"

namespace mrd {

enum GlowExtract : int {
    kGxHighlights = 1,  // e0 threshold, e1 knee, e2 gain, e3..e5 tint
    kGxDarks = 2,       // e0 threshold: amount = (thr - luma)+ / thr, in slot 0 and alpha
    kGxEdges = 3,       // e0 threshold, e2 gain, e3..e5 color: Sobel |grad(luma*alpha)|
    kGxMask = 4         // e0 threshold, e1 softness, e3..e5 color, e6 1 = source color
};

enum GlowComposite : int {
    kGcAdd = 1,       // c0 intensity, c9 glow only
    kGcScreen = 2,    // c0 intensity, c9 glow only
    kGcDarken = 3,    // c0 darkness: out = src * (1 - k), smoke past the layer
    kGcOrthicon = 4,  // c0 darkness, c1 threshold, c2 softness: darken around highlights
    kGcRainbow = 5,   // c0 intensity, c1/c2 local mask, c3 cycles, c4 phase, c9 glow only
    kGcAura = 6,      // c0 intensity, c3 frequency, c4 phase, c5 sharpness, c7 color cycles
    kGcDist = 7,      // c0 intensity, c1/c2 local mask: glow only into the darker side
    kGcBandPass = 8   // out = c1 gray + c0 x G (SIGNED, unclamped: difference of scales),
                      // c2 > 0.5 mono (luma of G); alpha = the source's
};
// Noise attenuation (any glow-adding composite) when c8 > 0: the glow is
// multiplied by two sliding value-noise layers at the FULL-RES layer position
// — c6 cell (full-res px), c8 contrast, c11 slide offset (full-res px,
// already speed x time); salt picks the pattern.

struct GlowFxArgs {
    int extract = kGxHighlights;
    float e[8] = {0.6f, 0.f, 1.f, 1.f, 1.f, 1.f, 0.f, 0.f};
    int nscales = 1;
    float wx[4][4] = {{0}}, wy[4][4] = {{0}};  // per scale, per slot (render px)
    float g[4] = {1.f, 0.f, 0.f, 0.f};         // scale weights (may be negative)
    int rxs[4] = {0}, rys[4] = {0};            // per-scale support radii (in the
                                               // scale's own pixels: /pf when pf > 1)
    int pf[4] = {1, 1, 1, 1};                  // per-scale pyramid factor (1 = direct)
    int rx = 0, ry = 0;                        // apron: max reach over scales (render px)
    int filter = 1;                            // 1 gauss, 2 triangle, 3 box
    int composite = kGcAdd;
    float c[12] = {1.f, 0.5f, 0.f, 1.f, 0.f, 1.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f};
    uint32_t salt = 0;
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0) (render px)
    float inv_dsx = 1.f, inv_dsy = 1.f;
    int origin_x = 0, origin_y = 0;        // src coord of dst(0,0)
    // Depth slices (Z glow): zlayers >= 2 (= nscales) makes scale s blur
    // E x hat_s(t) instead of E — t = the depth at the extract pixel (the
    // Depth layer's premultiplied luma, else the source's; 0 = near after
    // depth_invert) mapped from [znear, zfar] to [0, 1], and
    // hat_s = max(0, 1 - |t (L - 1) - s|). The hats sum to 1, so scale s is
    // depth layer s's glow with its own widths and weight (a source pixel
    // between two layers glows with both, split linearly). GPU:
    // MrdGlowZSlice (E -> Es) ahead of the scale's H / down pass.
    int zlayers = 0;
    int has_depth = 0, depth_invert = 0;   // has_depth: the second view (depth / back) is connected
    float znear = 0.f, zfar = 1.f;
    int origin2_x = 0, origin2_y = 0;      // second-view coord of dst(0,0)
    // Edge flash (two layers; nscales 2): scale 0 blurs the source's (the
    // Front's) extract, scale 1 the second view's (the Back's) extract x
    // (1 - Front alpha) — the back light visible around the front — each into
    // its own accumulator; then G = (1 - aF) G0 + aF G1 (the front's glow lands
    // on the back, the back's on the front's edges) is composited as usual
    // over S = Front over Back. GPU: MrdGlowFlashBack (-> E1), the two scales,
    // MrdGlowFlashMix (acc, acc2 -> acc), MrdGlowFlashBase (-> S), then the
    // usual composite reading S.
    int flash = 0;
};

// Quadratic soft knee around thr (knee half-width soft); soft 0 = (c - thr)+.
inline float GlowKnee(float c, float thr, float soft) {
    if (soft <= 0.f) return c > thr ? c - thr : 0.f;
    const float lo = thr - soft;
    if (c <= lo) return 0.f;
    if (c >= thr + soft) return c - thr;
    const float d = c - lo;
    return d * d / (4.f * soft);
}

inline float GlowSmooth(float e0, float e1, float x) {
    if (e1 <= e0) return x < e0 ? 0.f : 1.f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

// Configures scale s from per-slot widths (render px): a narrow scale blurs
// at full resolution; a wide one (every nonzero width >= 32 px) takes the
// PYRAMID path — box-downsample E by f (a power of two, keeping >= 16 px of
// low-res width, f <= 64), blur at 1/f with the width corrected for the box +
// bilinear stages (w_L = sqrt(w^2 - f^2) / f: their variance f^2/4 folds back
// into the Gaussian's), bilinear-upsample into the accumulator. Blocks align
// to LAYER coordinates, so ROI renders match full-frame ones; the apron grows
// to (radius_L + 3) * f so every block a dst pixel reaches lies inside E.
// A scale's reach is capped at kGlowMaxReach render px (the kernel is then
// truncated and renormalized, as the blur module does at its radius cap).
inline constexpr int kGlowMaxReach = 1024;
void GlowSetScale(GlowFxArgs& a, int s, const float wx[4], const float wy[4], float g);

inline int GlowFloorDiv(int v, int f) { return v >= 0 ? v / f : -((-v + f - 1) / f); }

// Extract at dst-relative pixel (x, y) (may lie in the apron).
template <class P>
F4 GlowExtractPixel(const ConstView<P>& src, const GlowFxArgs& a, int x, int y);
// Composite of the accumulated glow G at dst pixel (x, y).
template <class P>
F4 GlowCompositePixel(const ConstView<P>& src, const GlowFxArgs& a, F4 G, int x, int y);

// Depth-slice position t in [0, 1] at dst-relative (x, y) (may lie in the
// apron); depth may be empty (w == 0) when has_depth is 0 — the source is used.
template <class P>
float GlowDepthT(const ConstView<P>& src, const ConstView<P>& depth, const GlowFxArgs& a, int x, int y);

inline float GlowZHat(float t, int layers, int s) {
    const float h = 1.f - std::fabs(t * (float)(layers - 1) - (float)s);
    return h > 0.f ? h : 0.f;
}

template <class P>
void GlowFxRender(const ConstView<P>& src, const View<P>& dst, const GlowFxArgs& args);
template <class P>
void GlowFxRender(const ConstView<P>& src, const ConstView<P>& depth, const View<P>& dst, const GlowFxArgs& args);

}  // namespace mrd
