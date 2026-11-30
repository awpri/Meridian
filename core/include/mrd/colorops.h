// mrd_core: the color-op engine — ONE per-pixel function, many effects.
//
// Every point effect in the Color / Stylize / Film families that maps a pixel
// (plus, optionally, its full-res position) to a pixel is an `op` over a small
// parameter vector: p[16] floats, i[4] ints, a salt. Host decode packs the UI
// into that vector (precomputing anything not per-pixel), so each effect is a
// manifest + a decode; the GPU runs one shared kernel body
// (core/kernels/mrd_colorops_device.h — keep expression ORDER identical).
// Alpha passes through untouched unless an op documents otherwise. HDR-safe:
// no clamping except where the op is defined by it; 8/16 clamp at store.
#pragma once
#include <cmath>
#include <cstdint>

#include "mrd/colorspace.h"
#include "mrd/image.h"
#include "mrd/noise.h"

namespace mrd {

enum ColorOpCode : int {
    kOpGamma = 1,          // p0..2 exponents r,g,b (sign-mirrored pow)
    kOpInvert = 2,         // i0 channel mode (1 RGB,2 R,3 G,4 B,5 A,6 luma,7 chroma,8 RGBA); p0 amount
    kOpChromaClamp = 3,    // p0 chroma scale, p1 max chroma, p2 luma scale, p3 min luma, p4 max luma; i0 clamp luma
    kOpTint = 4,           // p0..2 dark, p3..5 light, p6 amount; i0 preserve luma
    kOpChannelShuffle = 5, // i0..3 source per out channel (see ShuffleSource); p0..3 scale, p4..7 offset
    kOpMatrix = 6,         // p0..11 3x4 row-major (m00 m01 m02 off0 ...), p12 amount
    kOpPosterize = 7,      // p0 levels, p1 dither; i0 per-channel (1) or luma-locked (2)
    kOpSolarize = 8,       // p0 threshold, p1 softness; i0 1 per-channel, 2 luma-driven
    kOpPseudoColor = 9,    // p0 cycles, p1 hue offset, p2 saturation, p3 amount; i0 keep brightness
    kOpDuotone = 10,       // p0..2 dark, p3..5 light, p6 amount, p7 balance exponent
    kOpTritone = 11,       // p0..2 dark, p3..5 mid, p6..8 light, p9 mid point, p10 amount
    kOpQuadtone = 12,      // p0..11 four colors (dark..light), p12 amount
    kOpMonochrome = 13,    // p0..2 weights (sum 1), p3..5 tint, p6 amount
    kOpGamutWarning = 14,  // p0 min luma, p1 max luma, p2 max chroma, p3..5 flag color, p6 stripe period (render px); i0 others: 1 original, 2 gray, 3 transparent
    kOpBleachBypass = 15,  // p0 amount, p1 contrast
    kOpTwoStrip = 16,      // p0 amount, p1 fringe (synthetic blue)
    kOpThreeStrip = 17,    // p0 amount, p1 separation
    kOpZebraTone = 18,     // p0 cycles, p1 phase (radians), p2 amount; i0 1 luma (B&W), 2 per channel
    kOpScanlines = 19,     // p0 period (full-res px), p1 darkness, p2 noise, p3 triad; i0 mono
    kOpStaticGrain = 21,   // p0 color amplitude, p1 mono amplitude; salt = seed x frame key.
                           // Per RENDER pixel (no coherency, resolution-dependent by design)
    kOpLinearGradient = 20, // p0,p1 start, p2,p3 end (layer px), p4..6 c0, p7..9 c1, p10 noise, p11 opacity; i0 blend (1 normal,2 multiply,3 screen,4 add,5 overlay); i1 gradient opaque
    kOpColorSpace = 22,    // mrd/colorspace.h: i0 input transfer, i1 output transfer (CsTransfer), i2 clamp (1 none, 2 negatives, 3 0..1);
                           // p0..8 the gamut matrix (row-major, linear), p9 linear gain (exposure), p10 amount
    kOpHotspots = 23       // the bright areas, hue and saturation intact (one scalar scales all three channels):
                           // i0 1 extract (c w), 2 stretch ((Y - t)+ / (1 - t) / Y c w); w = smoothstep(t, t + soft, Y);
                           // p0 threshold, p1 softness, p2 boost, p3 amount
};

struct ColorOpArgs {
    int op = 0;
    int i[4] = {0, 0, 0, 0};
    uint32_t salt = 0;
    float p[16] = {0};
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    float inv_dsx = 1.f, inv_dsy = 1.f;    // render -> full-res
    int origin_x = 0, origin_y = 0;        // src coord of dst(0,0)
};

// Rec.709 (same weights as mrd::Luma709; restated so this header stands alone).
inline float OpLuma(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }
inline float OpClamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
inline float OpSmooth(float e0, float e1, float x) {
    if (e1 <= e0) return x < e0 ? 0.f : 1.f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}
inline float OpSignedPow(float x, float e) {
    return x > 0.f ? std::pow(x, e) : (x < 0.f ? -std::pow(-x, e) : 0.f);
}
inline float OpShuffleSource(int s, const F4& c, float y) {
    switch (s) {
        case 1: return c.r;
        case 2: return c.g;
        case 3: return c.b;
        case 4: return c.a;
        case 5: return y;
        case 6: return 0.f;
        case 7: return 1.f;
        case 8: return 1.f - c.r;
        case 9: return 1.f - c.g;
        case 10: return 1.f - c.b;
        case 11: return 1.f - c.a;
        default: return 1.f - y;  // 12
    }
}
// Hue (turns) -> fully saturated RGB (branch-free hexcone).
inline void OpHue(float h, float* r, float* g, float* b) {
    h = h - std::floor(h);
    float x = h * 6.f - 3.f;
    *r = OpClamp01((x < 0.f ? -x : x) - 1.f);
    x = h * 6.f - 2.f;
    *g = OpClamp01(2.f - (x < 0.f ? -x : x));
    x = h * 6.f - 4.f;
    *b = OpClamp01(2.f - (x < 0.f ? -x : x));
}

// The engine function. lx/ly = layer coords of the pixel center (render px).
F4 ColorOp(const ColorOpArgs& a, F4 c, float lx, float ly);

template <class P>
void ColorOpRender(const ConstView<P>& src, const View<P>& dst, const ColorOpArgs& args);

}  // namespace mrd
