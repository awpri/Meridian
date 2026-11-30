// mrd_core: the motion-transition engine (Tier-8 motion transitions: card
// flip, swishes, whip, strip slides, flutter cut).
//
// A = this layer, B = the Transition To / Background layer (transparent when
// absent). Both live in A's layer frame (render px); each side is a CARD —
// exactly its layer rect [0, lw] x [0, lh] — seen through an inverse map
// (output layer point -> side layer point):
//   mode 1 transform: a 3x3 homography per side (2-D moves and 3-D card
//     moves under a pinhole camera), given at kMotionKeys keys across the
//     shutter; motion blur = `samples` stratified taps (jittered per pixel),
//     the map lerped between keys.
//   mode 2 strips: side A cut into strips across the slide direction (p0, p1);
//     strip k slides along it by an eased, staggered offset (MotionStripOffset),
//     `samples` taps across the shutter [u - h, u + h].
//   mode 3 parallax strips: three depth layers (far to near) of strips running
//     along (p0, p1), each layer drifting across by its own share of p6; a
//     strip is a glass slab showing a side shifted along it and bent across
//     it (MotionParallaxMap). i0 = 0: strips of A over A, widths growing with
//     the Amount p5 (staggered by p11; present with probability p10); i0 = 1
//     (transition): strips of B over A that grow to cover the frame as the
//     progress p5 runs, their shift / bend / edge highlight easing to none.
// A card tap is a bilinear premultiplied sample (Hold edges) times an
// analytic coverage of the rect (distance to the nearest rect edge in OUTPUT
// px, from the map's local gradient, as a one-pixel ramp) — so the card edge
// is antialiased and its transparent pixels stay transparent. An optional RGB
// split samples R and B at the output point +/- (split_x, split_y).
// Then the sides combine (`comp`, premultiplied, straight out):
//   1 A card over B: A + B x (1 - coverage of A)  (A's own alpha keeps holes)
//   2 B card over A,  3 dissolve A x (1 - mix) + B x mix,  4 sum A + B,
//   5 copy A, 6 copy B (bit-exact: the transition endpoints / flutter cuts),
//   7 solid color p0..p2, 8 inverted A, 9 inverted B (straight rgb -> 1 - rgb).
// `statics` bit 0/1: that side is unmoved — read directly (exact, no blur).
// GPU mirror: core/kernels/mrd_motion_device.h (MrdMo*) — same order.
#pragma once
#include <cstdint>

#include "mrd/image.h"

namespace mrd {

inline constexpr int kMotionKeys = 4;
inline constexpr int kMotionMaxSamples = 32;

enum MotionMode : int { kMoTransform = 1, kMoStrips = 2, kMoParallax = 3 };
enum MotionComp : int {
    kMoCardA = 1, kMoCardB, kMoDissolve, kMoSum, kMoCopyA, kMoCopyB, kMoColor, kMoInvertA, kMoInvertB
};

struct MotionArgs {
    int mode = kMoTransform;
    int comp = kMoCopyA;
    int samples = 1;     // 1..kMotionMaxSamples
    int statics = 0;     // bit 0: A unmoved, bit 1: B unmoved
    float mix = 0.f;     // dissolve: B weight
    float key[2][kMotionKeys][9] = {};  // [side][key] row-major inverse maps
    float split_x = 0.f, split_y = 0.f; // RGB split (render px)
    float lw = 1.f, lh = 1.f;           // card rect (layer frame, render px)
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int ease = 1;        // strips: 1 linear, 2 smooth, 3 ease in, 4 ease out
    int i[3] = {0, 0, 0};  // strips: i0 order, i1 direction mode
    uint32_t salt = 0;
    // Strips: p0,p1 slide direction (unit), p2 strip width, p3,p4 frame
    // center, p5 progress u, p6 shutter half-width h, p7 stagger, p8 travel,
    // p9 first strip index, p10 strip count - 1. Color: p0..p2.
    // Parallax: p0,p1 strip direction, p2 pitch, p3,p4 frame center, p5
    // amount / progress, p6 drift, p7 shift, p8 bend, p9 width (fraction of
    // the pitch), p10 density, p11 stagger, p12 edge highlight.
    float p[16] = {};
    int origin_x = 0, origin_y = 0;    // A coord of dst(0,0)
    int origin2_x = 0, origin2_y = 0;  // B coord of dst(0,0)
};

// Eased 0..1 (clamped input).
inline float MotionEase(int id, float v) {
    v = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
    if (id == 2) return v * v * (3.f - 2.f * v);
    if (id == 3) return v * v;
    if (id == 4) return 1.f - (1.f - v) * (1.f - v);
    return v;
}

// Strip slide offset (render px, along p0/p1) at layer point (lx, ly), progress u.
float MotionStripOffset(float lx, float ly, float u, const MotionArgs& a);

// b may be empty (w == 0): B is transparent.
template <class P>
void MotionRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst, const MotionArgs& args);

}  // namespace mrd
