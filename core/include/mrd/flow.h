// mrd_core: a block-matching motion field between two frames — the
// "optical flow lite" behind MRD Retime's Motion Compensated mode. All
// geometry is in layer coordinates, so the field never depends on the ROI.
//
// Per frame: Q = 8-bit premultiplied luma (as Stabilize's StabQ). Hierarchy:
//   1. A coarse image C_k = the 4 x 4 box mean of Q (rounded) of frame k.
//   2. Per block (the layer cut into `block` x `block` render-px cells, block a
//      multiple of 4): an exhaustive integer search in C of the block grown by
//      half a block on each side ((block / 2)^2 coarse pixels: overlap with the
//      neighbors disambiguates a repeating texture) over dx, dy in [-cr, cr], cost = 16 SAD +
//      dx^2 + dy^2 (a flat region picks 0, not the first scan candidate).
//   3. The same block at full resolution about 4 x the coarse vector and, when
//      that is not 0, about 0 as well (a static area must not be lost to a
//      coarse mismatch), +-3 px each, the same cost form with the total vector
//      (earliest candidate on ties): the block's integer vector v,
//      meaning frame 1 at p + v shows what frame 0 shows at p. A block is
//      measurable only when its structure tensor (Q's central differences,
//      exact int64) is strong in both directions: trace >= 16 per pixel and
//      det / trace^2 >= 1 / 21 — a smooth gradient or a straight edge fixes
//      only the motion across it (the aperture problem), and its guess would
//      outvote the textured blocks.
//   4. Per block, the vector smoothed: the component-wise median over the
//      measurable blocks of its 3 x 3 neighborhood; a block that is not
//      measurable takes the median over the measurable blocks within 3 blocks
//      (7 x 7); 0 when there are none.
//   5. Per pixel, the bilinear interpolation between block centers of the
//      smoothed vectors -> a float plane (red = vx, green = vy, render px).
// Everything but step 5 is integer arithmetic, so every device agrees exactly;
// step 5 is a few float operations in a fixed order. Device mirror:
// core/kernels/mrd_flow_device.h (MrdFlowDown / Coarse / Refine / Smooth / Field).
#pragma once

#include <cmath>

#include "mrd/image.h"

namespace mrd {

inline constexpr int kFlowMaxCoarse = 12;  // coarse search radius cap (coarse px = 4 render px)

struct FlowArgs {
    int block = 16;                        // render px, a multiple of 4, >= 8
    int cr = 8;                            // coarse search radius (coarse px)
    float lw = 1.f, lh = 1.f;              // layer frame (render px)
    float wx0[2] = {0.f, 0.f}, wy0[2] = {0.f, 0.f};  // layer coords of frame world k's (0, 0) (integral)
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0, 0)
};

inline int FlowBlocksX(const FlowArgs& a) { return ((int)std::ceil(a.lw) + a.block - 1) / a.block; }
inline int FlowBlocksY(const FlowArgs& a) { return ((int)std::ceil(a.lh) + a.block - 1) / a.block; }
inline int FlowCoarseW(const FlowArgs& a) { return ((int)std::ceil(a.lw) + 3) / 4; }
inline int FlowCoarseH(const FlowArgs& a) { return ((int)std::ceil(a.lh) + 3) / 4; }

// 8-bit premultiplied luma of a straight pixel (= StabQ).
inline int FlowQ(const F4& c) {
    float v = (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) * c.a;
    v = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
    return (int)(v * 255.f + 0.5f);
}

// Q of frame world f at world pixel (fx, fy); 0 outside it.
template <class P>
inline int FlowTap(const ConstView<P>& f, int fx, int fy) {
    if (f.w <= 0 || fx < 0 || fy < 0 || fx >= f.w || fy >= f.h) return 0;
    return FlowQ(Traits<P>::load(f.at(fx, fy)));
}

// Coarse image of frame k (cw x ch ints), step 1.
template <class P>
void FlowCoarse(const ConstView<P>& f, const FlowArgs& a, int k, int* C);

// Step 2: block (bi, bj)'s coarse vector (coarse px).
void FlowCoarseSearch(const int* C0, const int* C1, const FlowArgs& a, int bi, int bj, int* vx, int* vy);

// Step 3: the full-resolution vector and validity (1 / 0) of block (bi, bj) about 4 x (cvx, cvy).
template <class P>
void FlowRefine(const ConstView<P>& f0, const ConstView<P>& f1, const FlowArgs& a, int bi, int bj, int cvx, int cvy,
                int* vx, int* vy, int* valid);

// Step 4 for block (bi, bj) over nbx x nby blocks (v / valid arrays row-major).
void FlowSmoothBlock(const int* vx, const int* vy, const int* valid, int nbx, int nby, int bi, int bj, int* sx,
                     int* sy);

// Step 5 for the pixel at layer coords (lx, ly) (pixel center): the interpolated vector.
void FlowField(const int* sx, const int* sy, int nbx, int nby, int block, float lx, float ly, float* vx, float* vy);

// Steps 1-5: the field over out's pixels (layer coords layer_x0 + x + 0.5, ...).
template <class P>
void FlowEstimate(const ConstView<P>& f0, const ConstView<P>& f1, const FlowArgs& a, const View<PxF>& out);

}  // namespace mrd
