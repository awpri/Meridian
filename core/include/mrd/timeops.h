// mrd_core: the time engine (Tier-7 TimeOps: echo, time average, freeze /
// grab, motion detection, time displacement / slice, per-channel time).
//
// Per pixel, the current frame C and n frames at other times F_k (checked out
// by aegl's TimeOp machinery, FrameSet) are folded left to right:
//   acc = Init(C);  for k: acc = Step(acc, F_k(x) x w_k(x));  out = Final(acc, C)
// with one of the ops (premultiplied accumulators):
//   sum     acc += w F         (C weighted by cur_w first); Final x norm
//   screen  acc = acc + wF - acc wF (per channel, straight color) — light echoes
//   max     acc = max(acc, wF)
//   behind  acc += (1 - acc.a) wF  (C in front, echoes stacked behind it)
//   diff    acc = max(acc, w |luma(F) - luma(C)|); Final = a motion matte
//           smoothstep(thr, thr + soft) shown as matte / tint / cutout.
//   nearest acc = whichever of acc / F (straight color) lies closest to the
//           match color tint (squared RGB distance; transparent never wins) —
//           a temporal collector for clean plates.
//   bilateral acc += w F x exp(-((luma F - luma C) / thr)^2) — a bilateral
//           filter in time (C weighted by cur_w first): static grain averages
//           out, moving detail keeps its own frame. Final = acc.rgb / acc.a
//           with C's alpha (C where acc.a is 0).
// A frame tap is a direct read (exact) or, with `affine`, a premultiplied
// bilinear sample at the frame's 2x3 map of the layer point (echo transforms,
// feedback zooms). Weights w_k are per channel (per-channel time warp) and may
// be multiplied per pixel by a hat weight max(0, 1 - |s(x) - sel_k|) of a
// selector s(x) from the map layer's luma (sel_mode 1: time displacement) or
// the row (sel_mode 2: time slice), which sum to 1 across frames.
// The GPU runs Init, one Step pass per frame (ping-pong accumulators) and
// Final (aegl/time_effect.h); device mirror: core/kernels/mrd_time_device.h.
#pragma once

#include "mrd/image.h"

namespace mrd {

inline constexpr int kTimeMaxFrames = 16;

// The first frame of the n-frame group frame f falls in (groups start at frame
// 0; floor division, so negative frames hold too): MRD Freeze Frame's
// "1 1 1 1 1 6 6 6 6 6 11" (n = 5, frames counted from 1).
inline long TimeHoldEvery(long f, long n) {
    n = n < 1 ? 1 : n;
    const long q = f >= 0 ? f / n : -((-f + n - 1) / n);
    return q * n;
}

enum TimeOpKind : int { kToSum = 1, kToScreen, kToMax, kToBehind, kToDiff, kToNearest, kToBilateral };

struct TimeFrame {
    float w[4] = {1.f, 1.f, 1.f, 1.f};  // per-channel weight (r, g, b, a)
    int affine = 0;                      // 1: bilinear at m x (layer point)
    float m[6] = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f};  // sx = m0 x + m1 y + m2, sy = m3 x + m4 y + m5
    float sel = 0.f;                     // this frame's selector value (sel_mode != 0)
    int origin_x = 0, origin_y = 0;      // frame world coord of dst(0,0)
    float world_x0 = 0.f, world_y0 = 0.f;  // layer coords of the frame world's (0,0)
    // Feedback distortions (affine taps only), applied to the tap point after
    // the affine: first the lens, s += lens x grad (the map's luma gradient at
    // the pixel: central differences, render px of luma per px, Hold edges;
    // needs TimeArgs::lens_on), then the bubble i = 1..bub_n times:
    //   s <- c + (s - c) (1 - bub u^2), u = 1 - |s - c|^2 / bub_r^2 (only u > 0)
    // — a magnifying bubble about c = (bub_cx, bub_cy) (layer coords) of radius
    // bub_r (render px). MRD Feedback Bubble / Feedback Distort.
    float lens = 0.f;
    float bub = 0.f;
    int bub_n = 0;
    float bub_cx = 0.f, bub_cy = 0.f, bub_r = 1.f;
};

struct TimeArgs {
    int op = kToSum;
    int n = 0;                           // frames besides the current one
    TimeFrame f[kTimeMaxFrames];
    float cur_w = 1.f;                   // weight of the current frame in the fold
    float norm = 1.f;                    // sum: final scale (1 / total weight)
    float mix = 1.f;                     // output mix over the current frame
    int lens_on = 0;                     // 1: the map's luma gradient, 2: the flow plane's vector, feeds TimeFrame::lens
    int sel_mode = 0;                    // 0 none, 1 map luma, 2 row
    float sel_scale = 1.f, sel_bias = 0.f;  // s = bias + scale x (luma | row / lh)
    float thr = 0.1f, soft = 0.05f;      // diff: matte threshold / softness; bilateral: thr = sigma (luma)
    int out_mode = 0;                    // diff: 0 matte, 1 tint moving areas, 2 keep moving areas
    float tint[3] = {1.f, 0.2f, 0.2f};
    float layer_x0 = 0.f, layer_y0 = 0.f, lh = 1.f;
    int origin_x = 0, origin_y = 0;      // current src coord of dst(0,0)
    int origin2_x = 0, origin2_y = 0;    // map layer coord of dst(0,0)
};

// Deflicker (TimeGain): mean-color grids of the current frame and of a
// reference — the weighted frames around it (plus the current one), or the
// map layer — on a layer-anchored grid of gx x gy cells over the layer frame
// (8 x 8 direct samples per cell, fixed positions: ROI-independent; hosts pad
// globally). Per pixel both grids are interpolated bilinearly between cell
// centers and the pixel's color is scaled by reference / current (luma or per
// channel), clamped to [gmin, gmax], x strength. A single cell is a global
// (frame-wide) correction; more cells also fix uneven flicker. No per-pixel
// window: the correction field is smooth (a first draft averaged 81 sparse
// taps per pixel and aliased edges into ghost grids). GPU: MrdTimeGrid per
// image (accumulating), MrdTimeGainApply (aegl/time_effect.h).
// Matte (matte_mode 1 luma, 2 alpha): every cell sample of every image is
// weighted by the matte at the same layer point (premultiplied luma or alpha,
// clamped 0..1; transparent outside), so the means — and the correction — come
// from the matte's area only; a cell the matte misses keeps gain 1. Each
// neighboring frame is weighted by its own matte when the host supplies one
// per frame (frame_mattes: a moving matte), else by the current frame's.
inline constexpr int kTimeGainMaxCells = 32;

struct TimeGainArgs {
    int gx = 1, gy = 1;
    float lw = 1.f, lh = 1.f;              // layer frame (render px)
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int per_channel = 0, ref_map = 0;
    float gmin = 0.5f, gmax = 2.f, strength = 1.f;
    int n = 0;                             // reference frames (ref_map == 0)
    float cur_w = 1.f, norm = 1.f;         // reference = (cur_w C + sum F_k) x norm
    int origin_x = 0, origin_y = 0;        // current src coord of dst(0,0)
    int origin2_x = 0, origin2_y = 0;      // map coord of dst(0,0)
    int f_origin_x[kTimeMaxFrames] = {}, f_origin_y[kTimeMaxFrames] = {};
    int matte_mode = 0;                    // 0 none, 1 luma, 2 alpha (hosts zero it without a matte)
    int matte_aux = 0;                     // the matte world: 0 the first layer param, 1 the second
    int matte_x = 0, matte_y = 0;          // matte coord of dst(0,0)
    int frame_mattes = 0;                  // 1: frame k is weighted by its own matte (fm view k)
    int fm_x[kTimeMaxFrames] = {}, fm_y[kTimeMaxFrames] = {};  // frame k's matte coord of dst(0,0)
};

// One cell's premultiplied mean of view v whose (0,0) sits at layer (wx0, wy0),
// its samples weighted by matte (when a.matte_mode != 0; its (0,0) at layer
// (mx0, my0)).
template <class P>
F4 TimeCellMean(const ConstView<P>& v, float wx0, float wy0, int i, int j, const TimeGainArgs& a,
                const ConstView<P>& matte = ConstView<P>{}, float mx0 = 0.f, float my0 = 0.f);

template <class P>
void TimeGainRender(const ConstView<P>& cur, const ConstView<P>* frames, const ConstView<P>& map, const View<P>& dst,
                    const TimeGainArgs& args, const ConstView<P>& matte = ConstView<P>{},
                    const ConstView<P>* frame_mattes = nullptr);

// frames[k] may be empty (w == 0): that frame is transparent. map may be empty.
// flow (lens_on 2): a dst-aligned float plane whose red / green are a motion
// vector (render px) per pixel (mrd/flow.h), always 32f whatever P is.
template <class P>
void TimeRender(const ConstView<P>& cur, const ConstView<P>* frames, const ConstView<P>& map, const View<P>& dst,
                const TimeArgs& args, const ConstView<PxF>* flow = nullptr);

}  // namespace mrd
