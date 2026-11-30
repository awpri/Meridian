// mrd_core: the depth estimation engine — a classical, multi-cue, video-stable
// estimate of RELATIVE depth from the picture alone (no depth layer needed),
// behind MRD Depth Estimate and MRD Z Defocus's Depth Source = Estimated.
//
// What it is (and is not): a hand-built estimator from monocular cues that a
// compositor can reason about, fused and cleaned up so it does not flicker.
// It returns a normalized relative NEARNESS (1 = near, 0 = far; disparity-like:
// linear in 1 / distance, the domain a lens's circle of confusion is linear in)
// — not metric depth, and not a replacement for a trained network
// (docs/DEPTH_ENGINE.md says where it works and where it cannot). The
// DepthBackend interface at the bottom is the seam a CoreML / ANE model slots
// into; the classical estimator is its default implementation.
//
// Pipeline (every stage has a device mirror in core/kernels/mrd_depth_device.h,
// statement for statement; "cell" = one s x s block of the working grid):
//   1  Down       per frame, per cell: the alpha-weighted mean color, the alpha,
//                 and the luma statistics of the s x s full-resolution pixels
//                 (variance; mean |dY| at pixel lags 1 and 2 = the sharpness
//                 cue's raw material). The working grid is s = ceil(long side /
//                 480) px per cell, anchored at the layer's origin, so a half-
//                 resolution preview lands on the same grid as a full render.
//   2  Temporal   the centre frame's cells averaged with the frames around it,
//                 each weighted by a triangle in time x a gate on the cell's
//                 own color difference to the centre frame (a bilateral filter
//                 in time: static noise and flicker average out, moving detail
//                 keeps its own frame).
//   3  Cue        per cell, from the temporally stabilized cells:
//                   haze      dark channel (min over 7 x 7 cells of the
//                             premultiplied min(r, g, b)) — far when high
//                   detail    mean gradient G1 over 9 x 9 cells — near
//                   sat       luma-weighted saturation (max - min) / max over
//                             5 x 5 cells — near
//                   sharp     2 - G2 / G1 (G1, G2 = mean |dY| at lags 1, 2: a
//                             white-noise-sharp texture has G2 = G1, a smooth /
//                             defocused one G2 = 2 G1) over 5 x 5 cells — near
//                 each with a confidence (flat or dark cells carry no
//                 information).
//   4  Parallax   per adjacent frame pair, from mrd/flow.h run on the
//                 working-grid frames (the neighbour's exposure matched to the
//                 centre frame's first: a flicker of a few percent otherwise
//                 moves the block matches): the global motion (the median
//                 vector) is removed, the residual projected on its principal axis
//                 (oriented so the heavy tail is "near": inverse depth is right-
//                 skewed), normalized by the 5th..95th percentile range of the
//                 valid blocks -> a near-ness per cell + a confidence (a static
//                 scene, a lens zoom or a camera roll — a field a similarity
//                 about the picture explains —, flat areas, motion no neighbour
//                 agrees with — noise — carry none). Pairs average.
//   5  Rows       the median of each cue along every row of the grid (a 32-bin
//                 histogram, interpolated): "what is typical at this height".
//   6  Fuse       prior(y) = the ground plane's near-ness (linear in the row
//                 below the horizon, 0 above; the horizon is the `horizon`
//                 argument or, auto, where the top-connected bright band — the
//                 sky — ends) + sum over cues of gain x clamp(cue - its row
//                 median) x confidence: a cue only moves a cell away from what
//                 the ground prior says about its height, and a cue that
//                 carries nothing leaves the prior alone. Huber-style clamps
//                 keep one wrong cue from running away.
//   7  Guide      a guided filter (He & Sun) at the working grid, the cells'
//                 own luma as the guide, a (2 gr + 1)^2 window done as two
//                 separable sums (gr = 8 cells: wider than the flow's block-wide
//                 ramps, so the depth edges snap to the picture's): per cell
//                 a, b with q = a Y + b.
//   8  Apply      per output pixel: a, b interpolated bilinearly between cell
//                 centers, applied to the FULL-resolution pixel's luma, so depth
//                 edges follow image edges; then contrast / gamma / polarity /
//                 the overlay.
//
// Determinism: the grid, the flow (all integer), the histograms (integer counts)
// and the percentiles are exact on every device; the float stages (box sums,
// the guided filter's solve, exp / sqrt / atan2) agree to float ulps, so
// CPU, Metal and OpenCL differ by rounding only (the parity tests pin the
// bound). A cell whose value sits exactly on a histogram bin edge can flip a
// bin on a device whose last ulp differs — the interpolated median moves by
// at most one bin / count, never a visible step. Where the device and the CPU
// are NOT bit-identical is documented in docs/DEPTH_ENGINE.md.
#pragma once

#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>

#include "mrd/flow.h"
#include "mrd/image.h"

namespace mrd {

inline constexpr int kDepthMaxFrames = 8;     // window frames (centre + neighbours)
inline constexpr int kDepthTargetLong = 480;  // working grid: long side in cells
inline constexpr int kDepthMaxCell = 16;      // cell size cap (px) = device tile
inline constexpr int kDepthRowCues = 4;       // haze, detail, sat, sharp (parallax enters absolutely)
inline constexpr int kDepthBins = 32;         // row histogram bins
inline constexpr int kDepthParBins = 416;     // parallax percentile bins (0.25 px)
inline constexpr float kDepthParRange = 52.f; // px: parallax bins cover [-52, 52)
inline constexpr int kDepthFlowBlock = 8;     // flow block (working px)

struct DepthArgs {
    // Geometry (render px).
    float lw = 1.f, lh = 1.f;                   // layer frame
    float layer_x0 = 0.f, layer_y0 = 0.f;       // layer coords of dst(0, 0)
    // The frame window: n frames, `cur` is the current one. wx0/wy0 = layer
    // coords of frame world k's (0, 0) (integral); tw = temporal weight
    // (0 = absent). Adjacent frames (k, k + 1) with both present form a flow pair.
    int n = 1, cur = 0;
    float wx0[kDepthMaxFrames] = {}, wy0[kDepthMaxFrames] = {};
    float tw[kDepthMaxFrames] = {1.f};
    // Estimator.
    float prior = 0.8f;       // ground-plane prior strength 0..1
    float horizon = -1.f;     // ground starts at this fraction of the height from the top; < 0 = auto
    float atmosphere = 1.f;   // gain on haze / contrast / saturation
    float sharpness = 1.f;    // gain on the sharpness cue
    float parallax = 1.f;     // gain on motion parallax
    float tsigma = 0.08f;     // temporal gate: color difference (premultiplied RGB distance) at 1 sigma
    float edge = 0.002f;      // guided filter regularization eps (guide variance)
    int gr = 8;               // guided filter radius (cells)
    int flow_cr = 5;          // flow search radius (coarse px = 4 working px)
    // Output.
    int near_is_white = 0;    // polarity of the exported plane
    float contrast = 1.f;     // about 0.5
    float gamma = 1.f;        // out = value^gamma (before polarity)
    int show = 0;             // 0 depth map, 1 overlay on the source
    // Placement of dst in the current frame world (overlay reads the source).
    int origin_x = 0, origin_y = 0;
};

// ---------------------------------------------------------------- grid

struct DepthGrid {
    int lwI = 1, lhI = 1;   // layer size (render px, rounded)
    int cell = 1;           // px per cell
    int wc = 1, hc = 1;     // cells
};

inline DepthGrid DepthGridFor(float lw, float lh) {
    DepthGrid g;
    g.lwI = (int)std::floor(lw + 0.5f) < 1 ? 1 : (int)std::floor(lw + 0.5f);
    g.lhI = (int)std::floor(lh + 0.5f) < 1 ? 1 : (int)std::floor(lh + 0.5f);
    const int m = g.lwI > g.lhI ? g.lwI : g.lhI;
    int s = (m + kDepthTargetLong - 1) / kDepthTargetLong;
    s = s < 1 ? 1 : (s > kDepthMaxCell ? kDepthMaxCell : s);
    g.cell = s;
    g.wc = (g.lwI + s - 1) / s;
    g.hc = (g.lhI + s - 1) / s;
    return g;
}

// ---------------------------------------------------------------- stage data

// Per-cell statistics of one frame: the straight mean color (alpha-weighted),
// the mean alpha, and the luma variance and mean absolute differences.
struct DepthStat {
    float var = 0.f, g1 = 0.f, g2 = 0.f, pad = 0.f;
};

struct DepthCue {
    float f[4] = {0.f, 0.f, 0.f, 0.f};  // haze, detail, sat, sharp (each 0..1)
    float c[4] = {0.f, 0.f, 0.f, 0.f};  // their confidences 0..1
};

// Per-row baselines of the four atmospheric cues: median, number of confident cells, interquartile range.
struct DepthRow {
    float b[kDepthRowCues] = {};
    float n[kDepthRowCues] = {};
    float sp[kDepthRowCues] = {};
};

// Per cue: the slope of its row baseline against the ground prior and how far to trust it (0..1).
struct DepthCalib {
    float slope[kDepthRowCues] = {};
    float trust[kDepthRowCues] = {};
};

// Whole-frame parallax statistics of one flow pair (stage 4).
struct DepthParStats {
    float gx = 0.f, gy = 0.f;     // global motion (working px)
    float ux = 1.f, uy = 0.f;     // the near axis
    float lo = 0.f, range = 1.f;  // 10th percentile and 10..90 range of the projection
    float conf = 0.f;             // 0 = this pair carries nothing
    float coh = 0.f;              // diagnostics: the fraction of moving blocks that agree with their neighbours
    float gain = 1.f;             // diagnostics: the exposure gain applied to the neighbour frame before the match
    float sim = 0.f;              // diagnostics: the fraction of the residual motion a zoom + roll about the picture explains
};

// ---------------------------------------------------------------- stages

inline float DepthClamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
inline float DepthSmooth(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}
inline float DepthLuma(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }

// Stage 1 for cell (i, j) of frame world f (layer coords of its (0, 0): wx, wy).
template <class P>
void DepthDownCell(const ConstView<P>& f, int wx, int wy, const DepthGrid& g, int i, int j, PxF* A, DepthStat* B);

// Stage 2 for cell index idx: the frames' cells (null = absent) -> the stabilized cell.
void DepthTemporalCell(const PxF* const* A, const DepthStat* const* B, const float* tw, int n, int cur, float tsigma,
                       int idx, PxF* oA, DepthStat* oB);

// The temporal stage's gate on one cell of a neighbouring frame: exp(-d^2 / (2 tsigma^2)) with d the distance of the
// cells' premultiplied colors (1 = the same color, -> 0 as it differs). The stage multiplies it by the frame's
// triangle weight; the neural backend (mrd/depth_net.h) blends its per-frame predictions with the very same weight.
inline float DepthTemporalGate(const PxF& c, const PxF& c0, float tsigma) {
    const float dr = c.red * c.alpha - c0.red * c0.alpha, dg = c.green * c.alpha - c0.green * c0.alpha,
                db = c.blue * c.alpha - c0.blue * c0.alpha;
    return std::exp(-(dr * dr + dg * dg + db * db) * (1.f / (2.f * tsigma * tsigma)));
}

// Stage 3 for cell (i, j) of the stabilized grid.
void DepthCueCell(const PxF* SA, const DepthStat* SB, int wc, int hc, int i, int j, DepthCue* out);

// Stage 4a: the neighbour frame's exposure is matched to the centre frame's before the motion search (a flicker
// of a few percent otherwise moves the block matches): the row sums of the cells' premultiplied luma, then the
// gain centre / neighbour (0.5 .. 2, 1 when either frame is nearly black).
float DepthLumaRow(const PxF* A, int wc, int j);
float DepthGainOf(const float* rows0, const float* rows1, int hc);

// Stage 4: statistics of one pair's block vectors (valid blocks only), then the cell's near-ness.
void DepthParStatsOf(const int* vx, const int* vy, const int* ok, int nbx, int nb, DepthParStats* s);
void DepthParMeanBlock(const int* sx, const int* sy, int nbx, int nby, int bi, int bj, float* mx, float* my);
void DepthParCell(const float* mx, const float* my, const int* ok, int nbx, int nby, const DepthParStats& s, int i, int j,
                  float* near, float* conf);

// Stage 5 for row j: the cue baselines; then the cues' trends against the ground prior.
void DepthRowOf(const DepthCue* cues, int wc, int j, DepthRow* out);
void DepthCalibOf(const DepthRow* rows, int hc, float horizon, DepthCalib* out);

// Stage 6 for a cell in row j: the fused near-ness. rows = hc baselines (smoothed here over +-3 rows).
float DepthFuseCell(const DepthCue& cue, float par, float parc, const DepthRow* rows, const DepthCalib& cal, int hc,
                    int j, float horizon, float skyrow, const DepthArgs& a);

// The sky boundary of column i (first non-sky row) and the horizon (fraction of the height from the top) as
// their median; 0 when there is no sky.
float DepthSkyColumn(const PxF* SA, const DepthCue* cues, int wc, int hc, int i);
float DepthHorizonOf(const float* col, int wc, int hc);

// Stage 7a for cell (i, j): the horizontal window sums (over i - r .. i + r, clipped to the grid) of the guide I
// (the current frame's cell luma) and the near-ness p: t4 = {sum I, sum I^2, sum p, sum I p}.
void DepthGuideH(const PxF* GA, const float* nearv, int wc, int i, int j, int r, float* t4);
// Stage 7b: the vertical sums of those over j - r .. j + r -> the guided filter's a, b (q = a I + b).
void DepthGuideAB(const float* T, int wc, int hc, int i, int j, int r, float eps, float* a, float* b);

// Stage 8: the exported value at layer point (lx, ly) with full-resolution luma Y.
float DepthApplyValue(const float* ab, int wc, int hc, int cell, float lx, float ly, float Y);

// The export mapping (contrast, gamma, polarity) of a 0..1 near-ness.
inline float DepthExport(float n, const DepthArgs& a) {
    float v = DepthClamp01(n);
    v = DepthClamp01((v - 0.5f) * a.contrast + 0.5f);
    if (a.gamma != 1.f) v = std::pow(v, a.gamma);
    return a.near_is_white ? v : 1.f - v;
}

// ---------------------------------------------------------------- whole pipeline

// Everything the stages produce, kept so a DepthBackend (and the tests) can read it.
struct DepthWork {
    DepthGrid grid;
    int n = 0, cur = 0;
    std::vector<PxF> A[kDepthMaxFrames];        // raw per-frame cells
    std::vector<DepthStat> B[kDepthMaxFrames];
    bool present[kDepthMaxFrames] = {};
    std::vector<PxF> SA;                        // stabilized cells
    std::vector<DepthStat> SB;
    std::vector<DepthCue> cue;
    std::vector<float> par, parc;               // pair-averaged parallax near-ness + confidence
    std::vector<DepthRow> rows;
    DepthCalib calib;
    std::vector<float> skyrow;                  // per column: the first row that is not sky (hc when the column is all sky)
    float horizon = 0.f;
    std::vector<float> near;                    // fused near-ness per cell
    std::vector<float> gsum;                    // guided filter horizontal sums, 4 per cell
    std::vector<float> ab;                      // guided filter (a, b) per cell, interleaved
    int pairs_used = 0;
    DepthParStats pair_stats[kDepthMaxFrames];
    // Which estimator produced w.near: 0 = the classical one (the default, or a backend that does not say), 1 = a neural
    // backend (mrd/depth_net.h), 2 = a neural backend was asked for but its model was unavailable, so the classical
    // estimator ran instead (the caller reports it).
    int estimator = 0;
};

// The backend seam (a null backend pointer = the classical estimator). A backend turns the working grid's stabilized frame into a
// relative near-ness (1 = near) per cell; everything after it (the guided
// upsampling against the full-resolution picture, export mapping) is shared.
// The classical estimator is the default; a CoreML / ANE network (e.g. Depth
// Anything V2 Small) implements EstimateWork on the host from DepthWork::SA
// (+ per-frame cells for its own temporal handling) and returns its output
// resampled to the grid.
class DepthBackend {
public:
    virtual ~DepthBackend() = default;
    virtual const char* Name() const = 0;
    virtual void EstimateWork(const DepthArgs& a, DepthWork& w) const = 0;
};

// The classical multi-cue estimator as a backend object (none is kept in a global: the plug-ins' thread-safety
// scan allows no writable statics).
std::unique_ptr<DepthBackend> MakeClassicalDepthBackend();

// The window as the stages see it (n and cur inside their ranges, the current frame present and weighted), and stage 2 over
// a work whose per-frame cells (w.n, w.cur, w.present, w.A, w.B) are filled: the stabilized cells w.SA / w.SB. The CPU
// pipeline and the GPU neural plan (mrd/depth_gpu.h: its per-frame cells come back from the device) share them.
DepthArgs DepthSanitizedWindow(const DepthArgs& a);
void DepthStabilize(const DepthArgs& a, DepthWork& w);

// Stages 1-6 (frames -> w.near) with the given backend (null: the classical estimator).
template <class P>
void DepthAnalyze(const ConstView<P>* frames, const DepthArgs& a, DepthWork& w, const DepthBackend* be = nullptr);

// Stages 7-8 into dst (pixels at layer coords layer_x0 + x, layer_y0 + y); cur = the current frame for the
// overlay and the guide luma. dst may be a float plane (Q = PxF) whatever the frames' depth.
template <class P, class Q = P>
void DepthSynthesize(const ConstView<P>& cur, const DepthArgs& a, DepthWork& w, const View<Q>& dst);

// All stages.
template <class P, class Q = P>
void DepthRender(const ConstView<P>* frames, const DepthArgs& a, const View<Q>& dst, const DepthBackend* be = nullptr);

}  // namespace mrd
