// mrd_core: kernel-layer convolution (T1-15 Convolve). A = this layer, K = the
// kernel layer (its whole frame; hosts check it out with a global pad).
//
// The kernel is an n x n grid (n = 2r + 1) of weights resampled from K's
// buffer at the grid-cell centers (bilinear, Hold edges):
//   w = kind 0: luma(K) x alpha(K), 1: alpha(K), 2: luma(K); inverted (1 - w)
//   when `invert`; negative weights clamp to 0. No kernel layer: a disc.
// Computed once per render on the CPU (ConvolveWeights) and by the
// MrdConvolvePrep pass into an n x n scratch world on the GPU, in the same
// order. Then per pixel (MrdConvolve):
//   out = sum over the grid of A(x - (i - r), y - (j - r)) x w(i, j)
//         (premultiplied; color boosted by pow(c, gamma) before the sum and
//          taken back by pow(., 1 / gamma) after — Highlights), alpha = the
//          weighted alpha / sum(w); color x gain; mixed over A by mix.
// A convolution stamps the kernel's shape on every bright spot (a disc gives
// a defocus, a star a glare). GPU mirror: core/kernels/mrd_convolve_device.h.
#pragma once

#include "mrd/image.h"

namespace mrd {

inline constexpr int kConvolveMaxRadius = 16;

struct ConvolveArgs {
    int r = 0;           // kernel radius (render px), 0..kConvolveMaxRadius
    int kind = 0;        // 0 luma x alpha, 1 alpha, 2 luma
    int invert = 0;
    float gamma = 1.f;   // highlight boost exponent (>= 1 favors bright spots)
    float gain = 1.f;
    float mix = 1.f;
    int origin_x = 0, origin_y = 0;  // A coord of dst(0,0)
};

// Fills w[n * n] (row-major) from the kernel view (k.w == 0: disc); returns
// the weight sum.
template <class P>
float ConvolveWeights(const ConstView<P>& k, const ConvolveArgs& args, float* w);

template <class P>
void ConvolveRender(const ConstView<P>& a, const ConstView<P>& k, const View<P>& dst, const ConvolveArgs& args);

}  // namespace mrd
