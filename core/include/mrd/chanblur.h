// mrd_core: separable per-channel blur engine — Tier-1 blurs that filter the
// four channels with independent widths, optionally in another space.
//
//   H pass: pre-transform each tap (none / premultiply / RGB->YCbCr), blur each
//           channel along x with its own width -> float intermediate with a
//           vertical apron of ry rows;
//   V pass: blur each channel along y with its own width, post-transform
//           (none / unpremultiply / YCbCr->RGB with luma+chroma scales), then
//           optionally combine with the original pixel (soft focus).
//
// Weights are the blur module's (mrd::BlurWeight semantics, normalized by the
// sum over all taps — outside taps add zero, so Transparent edges fade).
// Edges: the warp engine's Transparent / Hold ("Repeat Edge Pixels"; hosts
// clip the output to the layer). Intermediate channel slots c0..c3 = R/Y,
// G/Cb, B/Cr, A. GPU mirror: core/kernels/mrd_chanblur_device.h (kernels
// MrdChanBlurH / MrdChanBlurV).
#pragma once
#include <cmath>

#include "mrd/image.h"
#include "mrd/warp.h"

namespace mrd {

enum ChanBlurPre : int { kCbPreNone = 0, kCbPrePremultiply = 1, kCbPreYCbCr = 2 };
enum ChanBlurPost : int { kCbPostNone = 0, kCbPostUnpremultiply = 1, kCbPostRGB = 2 };
enum ChanBlurCombine : int { kCbCombineNone = 0, kCbCombineSoftFocus = 1 };

struct ChanBlurArgs {
    float wx[4] = {0.f, 0.f, 0.f, 0.f};  // per-slot widths along x (render px)
    float wy[4] = {0.f, 0.f, 0.f, 0.f};  // ... along y
    int filter = 1;                      // 1 gauss, 2 triangle, 3 box
    int rx = 0, ry = 0;                  // support radii (max over slots)
    int pre = kCbPreNone, post = kCbPostNone, combine = kCbCombineNone;
    // q0 luma scale, q1 chroma scale (post RGB); q2 mix, q3 bloom luma
    // threshold, q4 bloom gain (soft focus: + blurred color * gain * (luma - thr)+).
    float q[8] = {1.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    WarpEdge edge = WarpEdge::Transparent;  // Transparent or Hold
    int origin_x = 0, origin_y = 0;         // src coord of dst(0,0)
};

// Rec.709 luma / chroma (Cb = (B - Y) / 1.8556, Cr = (R - Y) / 1.5748).
inline F4 ChanBlurPreT(const F4& s, int pre) {
    if (pre == kCbPrePremultiply) return F4{s.r * s.a, s.g * s.a, s.b * s.a, s.a};
    if (pre == kCbPreYCbCr) {
        const float y = 0.2126f * s.r + 0.7152f * s.g + 0.0722f * s.b;
        return F4{y, (s.b - y) / 1.8556f, (s.r - y) / 1.5748f, s.a};
    }
    return s;
}

template <class P>
void ChanBlurRender(const ConstView<P>& src, const View<P>& dst, const ChanBlurArgs& args);

}  // namespace mrd
