// mrd_core: stabilization (Tier-7 T7-08) — global block matching against
// neighboring frames, then a move of the current frame onto the smoothed
// camera path: v1 translation; v2 (motion 2) + a small rotation & scale fit
// from the four grid quarters' matches. No optical flow.
//
// Estimation, per neighbor frame F_k (aegl's TimeOp machinery, FrameSet): an
// integer SAD of 8-bit premultiplied luma q(.) on a gx x gy grid of layer
// points p (inset by the search radius r, so every candidate stays inside
// the layer) for every integer offset d in [-r, r]^2:
//     S_k(d) = sum_p |q(F_k(p + d)) - q(C(p))|
// Integers throughout, so every device finds the same minimum: the first in
// scan order (dy, then dx, ascending). Sub-pixel (optional): one
// Lucas-Kanade step about that minimum on q3 = q averaged over 3x3 (rounded;
// single pixels alias) — with g = the central differences of q3(F_k) at
// p + d and e = q3(F_k(p + d)) - q3(C(p)), integer sums A = sum gx^2,
// B = sum gx gy, C = sum gy^2, U = sum gx e, V = sum gy e give
//     delta = 2 (B V - C U, B U - A V) / (A C - B^2)   (clamped to +-1)
// (skipped when the texture is too one-dimensional to fix both axes). An
// exact integer match has e = 0, so its fraction is exactly 0 (a parabola
// through SAD values would not be). d_k says where the current frame's
// content sits in frame k.
// Path: m = amount x sum_k w_k d_k / (cur_w + sum_k w_k) (the current frame
// sits at d = 0), clamped to max_corr in length; out(x) = C(c + (x - c) /
// zoom - m) (bilinear, c = the layer center; edges transparent or held).
// A steady pan averages to ~0 over a centered window and is kept; jitter is
// removed.
// Rotation & scale (motion 2, v2): the translation is exactly the above (the
// whole-grid S table is the sum of the four quarter tables: the quarters
// partition the grid). Each 2 x 2 quarter q is also matched on its own (its
// minimum + fraction, and its texture: the smaller eigenvalue of its
// Lucas-Kanade structure tensor, ~0 where one direction only is textured);
// its deviation e_q = d_q - d from the whole-frame match, at its center offset
// X_q (px) from the layer center, fits the turn M = [[a, -b], [b, a]] by least
// squares weighted by texture: a = sum w (X.e) / sum w |X|^2, b = sum w (X x e)
// / sum w |X|^2 (clamped +-0.25), scaled by a smooth trust g =
//   smoothstep(0.05, 0.2, the third-best relative texture)
//   x smoothstep(0.15, 0.35 px, how far M moves the quarter centers)
//   x smoothstep(0.15, 0.3, the nearest quarter center / L, L = half diagonal)
//   x (1 - smoothstep(0.5, 1.5 px, the fit's weighted RMS residual))
// so a textureless quarter, a turn within matching noise, a small frame (no
// lever arm) or an inconsistent quarter (something moving in it) fade the
// turn out without pops. The path's turn (A, B) averages the frames' like m
// (the current frame at 0) x amount; out(x) = C(c + (I + M)^-1 (x' - c - m))
// with x' = c + (x - c) / zoom (v1's expression exactly when A = B = 0).
// GPU mirror: core/kernels/mrd_stab_device.h (MrdStabSad per frame into an S
// table — v2: the four quarter tables in its channels — MrdStabPick -> the
// frame's d (and v2: each quarter's d + texture) in a 1-row D world,
// MrdStabFit -> the path in a 1 x 1 world, MrdStabApply); aegl/stab_effect.h
// runs them.
// Split (so the Analyze button measures with the engine the live render uses):
// StabMeasure is the whole per-frame match (what StabRender does for each neighbor);
// StabPathFromMotions turns the weighted frame motions into the path; StabApply
// resamples the current frame onto it. StabRender is exactly those three in order.
// Analyzed motion source (StabArgs::preset): the path comes from the analysis the
// Analyze button stored (mrd/stabcache.h) instead of the neighbor frames; when
// StabArgs::sig_check is set the render first compares the current frame with the
// signature the analysis stored for it (StabSigCompute / StabSigMatch below) and
// falls back to the live match, from the neighbor frames the caller still supplies,
// for a frame whose content differs.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "mrd/image.h"
#include "mrd/timeops.h"

namespace mrd {

inline constexpr int kStabMaxRadius = 64;
inline constexpr int kStabMaxGrid = 48;

struct StabArgs {
    int n = 0;                          // neighbor frames
    float w[kTimeMaxFrames] = {};       // path weight of frame k (0: missing / unused)
    float cur_w = 1.f;                  // the current frame's weight (its d is 0)
    int r = 16;                         // search radius (render px); see StabRadius
    int gx = 24, gy = 16;               // sample grid
    int subpixel = 1;
    int motion = 1;                     // 1 translation (v1), 2 + rotation & scale (v2)
    float amount = 1.f;                 // correction scale
    float max_corr = 1e9f;              // correction length cap (render px)
    float zoom = 1.f;                   // scale about the layer center (hides edges)
    int edge = 1;                       // WarpEdge: 1 transparent, 4 hold
    int lw = 1, lh = 1;                 // layer size (render px)
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;     // current src coord of dst(0,0)
    int f_origin_x[kTimeMaxFrames] = {}, f_origin_y[kTimeMaxFrames] = {};  // frame k coord of dst(0,0)
    // Analyzed motion source: the path (render px; the turn as in StabPathTurn) is given, already weighted,
    // scaled by `amount` and clamped, instead of matched against the neighbor frames. sig_check != 0: use it
    // only while the current frame still matches `sig` (StabSigMatch), else match live (needs the frames).
    int preset = 0;
    float pre_mx = 0.f, pre_my = 0.f, pre_a = 0.f, pre_b = 0.f;
    int sig_check = 0;
    uint8_t sig[8] = {};
};

// The radius searched: a.r, capped so the inset grid keeps >= 8 px of layer.
inline int StabRadius(const StabArgs& a) {
    const int m = ((a.lw < a.lh ? a.lw : a.lh) - 8) / 2;
    int r = a.r < m ? a.r : m;
    r = r < kStabMaxRadius ? r : kStabMaxRadius;
    return r > 0 ? r : 0;
}

// Grid point i of g along a layer side of len px, inset by r (layer px).
inline int StabGridPos(int i, int g, int len, int r) { return r + ((2 * i + 1) * (len - 2 * r)) / (2 * g); }

// v2 quarter q (0..3: left / right, then top / bottom) of the grid: columns
// [i0, i1), rows [j0, j1).
inline void StabQuarter(const StabArgs& a, int q, int* i0, int* i1, int* j0, int* j1) {
    const int qi = q % 2, qj = q / 2;
    *i0 = qi * (a.gx / 2);
    *i1 = qi == 0 ? a.gx / 2 : a.gx;
    *j0 = qj * (a.gy / 2);
    *j1 = qj == 0 ? a.gy / 2 : a.gy;
}

// Quarter q's center offset from the layer center (layer px): the mean grid
// position of its points.
inline void StabQuarterCenter(const StabArgs& a, int r, int q, float* X, float* Y) {
    int i0, i1, j0, j1;
    StabQuarter(a, q, &i0, &i1, &j0, &j1);
    float sx = 0.f, sy = 0.f;
    for (int i = i0; i < i1; ++i) sx += (float)StabGridPos(i, a.gx, a.lw, r);
    for (int j = j0; j < j1; ++j) sy += (float)StabGridPos(j, a.gy, a.lh, r);
    *X = sx / (float)(i1 - i0) - (float)a.lw * 0.5f;
    *Y = sy / (float)(j1 - j0) - (float)a.lh * 0.5f;
}

// The turn (a, b) of one frame from its quarters' displacements (dx, dy),
// textures tex and center offsets (X, Y) (px) against the whole-frame shift
// (tx, ty), trusted as above; L = half the layer diagonal.
void StabFitTurn(const float* dx, const float* dy, const float* tex, const float* X, const float* Y, float L,
                 float tx, float ty, float* ta, float* tb);

// 8-bit premultiplied luma of a straight pixel.
inline int StabQ(const F4& c) {
    float v = (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) * c.a;
    v = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
    return (int)(v * 255.f + 0.5f);
}

// A luma plane: one byte per pixel holding StabQ of the pixel it stands for. The matcher reads
// nothing of a pixel but its StabQ, so measuring on a plane is bit-identical to measuring on the
// pixels (checked exhaustively in mrdtest); the analysis keeps planes, not frames, in memory.
struct PxQ {
    uint8_t q;
};
template <>
struct Traits<PxQ> {
    static constexpr float kWhite = 255.f;
    static F4 load(const PxQ& p) {
        const float v = (float)p.q * (1.f / 255.f);
        return {v, v, v, 1.f};
    }
    static PxQ store(const F4& c) { return {(uint8_t)StabQ(c)}; }
};

// Writes the lw x lh layer window of v (view (0,0) sits at layer (cx0, cy0); taps outside the view
// read as 0) as a luma plane: out[y * rowbytes + x].
template <class P>
void StabQPlane(const ConstView<P>& v, int lw, int lh, int cx0, int cy0, uint8_t* out, std::ptrdiff_t rowbytes);

// The S tables (the StabSad sums of every offset) of a luma-plane pair at once, for StabMeasure's fast path: valid when
// both planes are exactly the layer (lw x lh, layer (0,0) at their (0,0)), where the grid's inset keeps every tap of
// every candidate inside. tabs receives the whole-grid table (turn false) or the four quarter tables (turn true), each
// (2r + 1)^2 ints, dy-major. Bit for bit the integers StabSad gives (tested); several times faster (core/src/stabilize_fast.cpp).
void StabSadTablesQ(const ConstView<PxQ>& cur, const ConstView<PxQ>& f, const StabArgs& a, int r, bool turn,
                    std::vector<int>* tabs);

// S_k(dx, dy) for frame f whose (0,0) sits at layer (fx0, fy0); the current
// frame's (0,0) at layer (cx0, cy0). Taps outside a world read as 0.
// v2: over grid columns [i0, i1) x rows [j0, j1) only (a quarter).
template <class P>
int StabSad(const ConstView<P>& cur, const ConstView<P>& f, const StabArgs& a, int r, int cx0, int cy0, int fx0,
            int fy0, int dx, int dy, int i0, int i1, int j0, int j1);

// The integer minimum of an S table ((2r + 1)^2 row-major, dy-major; values
// exact integers in float), first in scan order: offsets (ix - r, iy - r).
void StabPick(const float* sad, int r, int* ix, int* iy);

// The Lucas-Kanade fraction about integer offset (dx, dy) over grid columns
// [i0, i1) x rows [j0, j1) (see above; 0 unless subpixel), and the texture there.
template <class P>
void StabRefine(const ConstView<P>& cur, const ConstView<P>& f, const StabArgs& a, int r, int cx0, int cy0, int fx0,
                int fy0, int dx, int dy, int i0, int i1, int j0, int j1, int subpixel, float* ox, float* oy,
                float* tex);

// The path correction m from the frames' displacements (frames with w 0 are
// skipped unread).
void StabPath(const float* dx, const float* dy, const StabArgs& a, float* mx, float* my);

// v2: the path's turn (A, B) from the frames' turns (frames with w 0 skipped).
void StabPathTurn(const float* ta, const float* tb, const StabArgs& a, float* A, float* B);

// One pair measurement: where the current frame's content sits in another frame.
struct StabMotion {
    float dx = 0.f, dy = 0.f;  // translation (px)
    float ta = 0.f, tb = 0.f;  // v2: the turn / scale M = [[ta, -tb], [tb, ta]] about the layer center
};

// How far a measurement can be trusted (what the analysis weighs hops by; the live render never asks for it).
struct StabInfo {
    // Information (inverse covariance) of (dx, dy) in px^-2: the Lucas-Kanade normal matrix over the grid
    // divided by 4 x the residual variance (the residual after the sub-pixel step, floored at the 8-bit
    // quantization noise). 0 where the grid holds no texture; unrealistically large for a clean match of a
    // textured scene (the analysis adds a systematic floor); small for noise or low contrast.
    double jxx = 0.0, jxy = 0.0, jyy = 0.0;
    float sigma_e = 0.f;    // rms residual (8-bit luma levels) after the sub-pixel step
    // Is the integer minimum a real match? Two views of the S table. z: (median - best) / robust sd of the table: how far
    // the minimum stands out of the bulk (sharp textures: high; smooth ones: low even for a perfect match). basin: (mean of
    // the minimum's 8 neighbours - best) / (median - best): ~1 for noise alone or an isolated spike, small where the
    // surface is a smooth basin around the minimum. Together (analysis gate) they separate matches that found their
    // peak (90 % within half a pixel) from ones that did not (< 10 %) on synthetic footage from clean to noise-only.
    float z = 0.f;
    float basin = 1.f;
    float std_cur = 0.f;    // contrast of the current frame over the grid (sd of its 3x3-averaged luma, levels)
    float std_f = 0.f;      // the same for the other frame at the matched positions
};

// The whole per-frame match (what StabRender does for each neighbor): the integer SAD search
// over the grid (v2: also the four quarter tables), the exact first minimum, the sub-pixel
// step, the quarters' turn fit. `cur` has layer (0,0) at (cx0, cy0), `f` at (fx0, fy0)
// (StabRender: layer_x0 - origin). info != null also fills what the analysis weighs it by.
template <class P>
StabMotion StabMeasure(const ConstView<P>& cur, const ConstView<P>& f, const StabArgs& a, int cx0, int cy0, int fx0,
                       int fy0, StabInfo* info = nullptr);

// The path (mx, my, A, B) of the frame motions m[0..a.n): a's weights, amount and max_corr clamp
// (frames with w 0 skipped; a.n above kTimeMaxFrames is clamped); v2: also the turn (A, B).
void StabPathFromMotions(const StabMotion* m, const StabArgs& a, float* mx, float* my, float* A, float* B);

// The current frame resampled onto the path (mx, my, A, B); zoom, edges, ROI as in StabRender.
template <class P>
void StabApply(const ConstView<P>& cur, const View<P>& dst, const StabArgs& a, float mx, float my, float A, float B);

// ---- frame signature: what an analysis remembers of each frame it measured ----
// 4 x 4 cells over the layer, each the mean 8-bit luma (StabQ) of 16 x 16 taps (tap i of a cell side c
// at layer position floor((2 (16 c + i) + 1) len / 128): resolution independent to a tap's rounding),
// kept as the 4-bit code min(15, sum / 4096): 16 nibbles, cell (ci, cj) in nibble cj * 4 + ci (even
// nibbles low). Integer arithmetic throughout, so every device (core/kernels/mrd_stab_device.h) agrees.
inline constexpr int kStabSigBytes = 8;
template <class P>
void StabSigCompute(const ConstView<P>& v, int lw, int lh, int cx0, int cy0, uint8_t out[kStabSigBytes]);
// Do two signatures describe the same picture? Cells may differ by one code (8 / 16 / 32 bpc and
// resolution rounding) and a few by a little more; a different clip differs by a lot. A guard
// against the analysis being applied to other footage, not a fingerprint.
bool StabSigMatch(const uint8_t a[kStabSigBytes], const uint8_t b[kStabSigBytes]);

// How StabRender produced its path.
enum StabSource : int {
    kStabLive = 0,            // matched against the neighbor frames
    kStabPreset = 1,          // the analysis' path
    kStabPresetRejected = 2   // an analysis was given but the frame no longer matches its signature: matched live
};

// frames[k] may be empty (w == 0): that frame is ignored. a.preset: the given path (see StabArgs).
template <class P>
StabSource StabRender(const ConstView<P>& cur, const ConstView<P>* frames, const View<P>& dst, const StabArgs& a);

}  // namespace mrd
