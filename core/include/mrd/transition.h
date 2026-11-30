// mrd_core: transition engine (INF-04) — the two-input compositor that the
// entire Tier-8 family plugs into.
//   field F(x,y) in [0,1]  (0 transitions first; per-shape functions)
//   pp = progress*(1+softness) - softness      (so 0 = all A, 1 = all B even soft)
//   M  = softness>0 ? smoothstep(F-softness, F, pp) : step(F <= pp)
//   (invert: F -> 1-F before the matte; progress 0/1 pinned to exactly A/B)
//   out = lerp(A, B, M)  per channel, straight alpha
// A plain dissolve is the field-free special case M = progress.
// Either input is nullable (base == nullptr) and both are bounds-guarded:
// the union result rect can exceed each input, and a disconnected layer
// param renders as transparent.
#pragma once
#include <cmath>
#include <cstdint>

#include "mrd/image.h"
#include "mrd/noise.h"

namespace mrd {

// Dissolve-through-X envelope: the intermediate effect's strength ramps 0 ->
// 1 at mid-transition -> 0, so frame 0 / frame 1 stay bit-pure copies of
// A / B (the core renderers are exact copies at strength 0).
inline float ThroughEnvelope(float p) {
    const float e = 1.f - std::fabs(2.f * p - 1.f);
    return e < 0.f ? 0.f : (e > 1.f ? 1.f : e);
}

template <class P>
inline F4 SampleOr0(const ConstView<P>& v, int x, int y) {
    if (!v.base || x < 0 || y < 0 || x >= v.w || y >= v.h) return F4{};
    return Traits<P>::load(v.at(x, y));
}

// Mirrored in the transition kernels — keep in sync.
// Contract (QA_CHECKLIST item 10): progress <= 0 is pure A and progress >= 1
// is pure B for EVERY field, soft or hard, inverted or not. Invert reverses
// the reveal ORDER (field -> 1 - field: a circle closes in from the corners,
// a line wipe starts from the far side) — never the transition's direction.
inline float TransitionMatte(float field, float progress, float softness, bool invert) {
    if (progress <= 0.f) return 0.f;
    if (progress >= 1.f) return 1.f;
    if (invert) field = 1.f - field;
    float m;
    const float pp = progress * (1.f + softness) - softness;
    if (softness < 1e-6f) {
        m = field <= pp ? 1.f : 0.f;
    } else {
        float u = (pp - (field - softness)) / softness;
        u = u < 0.f ? 0.f : (u > 1.f ? 1.f : u);
        m = u * u * (3.f - 2.f * u);
    }
    return m;
}

// The engine's crossfade (shared by every transition renderer).
inline F4 PremultMix(const F4& a, const F4& b, float m) {
    // Exact endpoints: at matte 0/1 a transition must be PURE A / PURE B
    // (QA_CHECKLIST item 10); the lerp form leaves 1-ulp residue otherwise.
    // Every GPU mix (MrdPremultMix and the inline copies) mirrors these branches.
    if (m <= 0.f) return a;
    if (m >= 1.f) return b;
    // Crossfade PREMULTIPLIED, then un-premultiply. Straight-RGBA lerp is
    // wrong when the sides' alphas differ: low-alpha content with bright
    // straight color (e.g. a glow halo) washes the mix toward its color over
    // its whole rect (2026-07-16 in-host report: "white box around the text
    // where the glow is"). Premult interpolation weights color by coverage.
    const float pr = a.r * a.a + (b.r * b.a - a.r * a.a) * m;
    const float pg = a.g * a.a + (b.g * b.a - a.g * a.a) * m;
    const float pb = a.b * a.a + (b.b * b.a - a.b * a.a) * m;
    const float oa = a.a + (b.a - a.a) * m;
    const float inv = oa > 1e-6f ? 1.f / oa : 0.f;
    return F4{pr * inv, pg * inv, pb * inv, oa};
}

// ---- Wipe edge (2026-11): a coloured border band and a glow along the wipe edge, a directional timing gradient, and
// the direction switch. Shared by every wipe (WipeCommon below, CircleWipeArgs, LineWipeArgs) and mirrored in
// core/kernels/mrd_transition_support.h (MrdWipeTimingField / MrdWipeEdgeDist / MrdWipeEdgeEnvelope /
// MrdWipeEdgeComposite, MRD_WIPE_APPLY) — keep in sync. The matte is TransitionMatte's, always: the band and glow
// never move the reveal (review 2026-11-06: a travel margin tied the edge's timing to the styling); they fade in and
// out with progress instead. Every default leaves a wipe exactly as it rendered before: grad_add 0 keeps the field,
// swap 0 keeps this layer first, active 0 skips the composite. Distances are FIELD units (the wipe's 0..1 travel),
// so a band's pixel width follows the shape's field.
struct WipeEdge {
    int active = 0;                 // nonzero: a band and / or a glow is drawn (the composite runs)
    int swap = 0;                   // 1: the wipe runs from the Transition To layer to this layer
    float reach = 0.f;              // how far the band / glow show from the edge's middle: |shift| + half width +
                                    // max(rim / 2, 3 glow widths). They fade in over the first reach / (1 + softness)
                                    // of the progress and out over the last (WipeEdgeEnvelope), and fade where the
                                    // pattern's field overshoots 0..1 by more than it (WipeShade)
    float grad_add = 0.f;           // timing gradient (>= 0): field -> (field + g * ramp) / (1 + g)
    float grad_dx = 0.f, grad_dy = 1.f;          // unit direction of the ramp (render-space layer coords)
    float grad_min = 0.f, grad_inv_range = 1.f;  // ramp = (p . dir - min) * inv_range: 0..1 over the layer frame
    float border_half = 0.f;        // half the band's width
    float border_soft = 0.f;        // width of the band's soft rim (0 = hard)
    float border_shift = 0.f;       // band centre relative to the edge (+ = ahead, on the side not yet wiped)
    float border_opacity = 0.f;     // 0..1 (0 = no band)
    float border_r = 0.f, border_g = 0.f, border_b = 0.f;
    float glow_r = 0.f, glow_g = 0.f, glow_b = 0.f;              // brightness x colour per channel (0 = none)
    float glow_inv_wr = 0.f, glow_inv_wg = 0.f, glow_inv_wb = 0.f;  // 1 / glow width per channel
    float noise_amp = 0.f;          // glow modulation depth (0 = steady)
    float noise_cell = 1.f;         // noise lattice cell, render px
    float noise_phase = 0.f;        // boil position (time x speed): the integer part reseeds the lattice
};

inline float WipeClamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

// The timing gradient: delays the reveal along a direction, so a pattern sweeps across the frame (Sapphire's Grad
// Add). The result stays in 0..1, so the endpoints still complete the frame.
inline float WipeTimingField(float f, float px, float py, const WipeEdge& e) {
    if (e.grad_add <= 0.f) return f;
    const float r = WipeClamp01((px * e.grad_dx + py * e.grad_dy - e.grad_min) * e.grad_inv_range);
    return (f + e.grad_add * r) / (1.f + e.grad_add);
}

// Signed distance (field units) from the middle of the matte's soft ramp (TransitionMatte's switch point): > 0 where
// the first layer still shows. `field` is already in reveal order (WipeShade applies Invert first).
inline float WipeEdgeDist(float field, float progress, float softness) {
    const float pp = progress * (1.f + softness) - softness;
    return field - (pp + 0.5f * softness);
}

// The band / glow's strength over the transition: 0 at progress 0 and 1, rising to 1 over the progress the edge needs
// to move `reach` (reach / (1 + softness), at most half the transition), smoothly. The ends stay exact A / B and the
// band never pops on at 0+ or off at 1-, whatever the pattern's field does outside 0..1.
inline float WipeEdgeEnvelope(float progress, float softness, float reach) {
    float r = reach / (1.f + softness);
    r = r < 1e-6f ? 1e-6f : (r > 0.5f ? 0.5f : r);
    float a = progress / r, b = (1.f - progress) / r;
    a = a < 0.f ? 0.f : (a > 1.f ? 1.f : a);
    b = b < 0.f ? 0.f : (b > 1.f ? 1.f : b);
    return a * a * (3.f - 2.f * a) * (b * b * (3.f - 2.f * b));
}

// The glow (added as light) and then the band (painted over it, so its colour shows and the glow surrounds it),
// premultiplied, at distance d from the edge; `fade` (0..1) scales both (WipeShade: the progress envelope and the overshoot).
inline F4 WipeEdgeComposite(const F4& c, float d, float px, float py, const WipeEdge& e, float fade) {
    const float t = std::fabs(d - e.border_shift);
    float ba = 0.f;
    if (e.border_opacity > 0.f && e.border_half > 0.f) {
        if (e.border_soft > 1e-6f) {
            float u = (e.border_half + 0.5f * e.border_soft - t) / e.border_soft;
            u = u < 0.f ? 0.f : (u > 1.f ? 1.f : u);
            ba = u * u * (3.f - 2.f * u);
        } else {
            ba = t <= e.border_half ? 1.f : 0.f;
        }
        ba *= e.border_opacity * fade;
    }
    float gr = 0.f, gg = 0.f, gb = 0.f;
    if (e.glow_r > 0.f || e.glow_g > 0.f || e.glow_b > 0.f) {
        const float tg = t > e.border_half ? t - e.border_half : 0.f;  // flat across the band, falling off outside
        float k = 1.f;
        if (e.noise_amp > 0.f) {
            const float fl = std::floor(e.noise_phase);
            const uint32_t s0 = (uint32_t)(int32_t)fl + 0x6D2B79F5u;
            float fr = e.noise_phase - fl;
            fr = fr * fr * (3.f - 2.f * fr);
            const float n0 = ValueNoise01(px, py, e.noise_cell, s0);
            const float n1 = ValueNoise01(px, py, e.noise_cell, s0 + 1u);
            const float n = n0 + (n1 - n0) * fr;
            k = 1.f + e.noise_amp * (2.f * n - 1.f);
            k = k < 0.f ? 0.f : k;
        }
        const float qr = tg * e.glow_inv_wr, qg = tg * e.glow_inv_wg, qb = tg * e.glow_inv_wb;
        gr = e.glow_r * k * fade * std::exp(-qr * qr);
        gg = e.glow_g * k * fade * std::exp(-qg * qg);
        gb = e.glow_b * k * fade * std::exp(-qb * qb);
    }
    float pr = c.r * c.a, pg = c.g * c.a, pb = c.b * c.a, pa = c.a;
    pr += gr;
    pg += gg;
    pb += gb;
    float gm = gr > gg ? gr : gg;
    gm = gm > gb ? gm : gb;
    pa = pa + (1.f - pa) * (gm < 1.f ? gm : 1.f);
    pr = pr * (1.f - ba) + e.border_r * ba;
    pg = pg * (1.f - ba) + e.border_g * ba;
    pb = pb * (1.f - ba) + e.border_b * ba;
    pa = pa * (1.f - ba) + ba;
    const float inv = pa > 1e-6f ? 1.f / pa : 0.f;
    return F4{pr * inv, pg * inv, pb * inv, pa};
}

// One wipe pixel from its RAW field (a shape may overshoot 0..1). Invert first (the pattern's reveal order, so the
// timing gradient keeps its documented direction), then the matte reads the clamped field (TransitionMatte: exact
// ends, the classic look), the band / glow the unclamped one, so a flat clamped area (FBM plateaus) is not one
// distance from the edge. They fade where the band's field sits apart from the matte's (|raw - clamp(raw)|, shrunk by
// the gradient) by more than their reach, and with progress at both ends (WipeEdgeEnvelope).
// Timing gradient -> matte -> direction -> premultiplied mix -> edge. Endpoints stay exact A / B (QA item 10).
inline F4 WipeShade(float raw, float px, float py, float progress, float softness, bool invert, F4 pa, F4 pb,
                    const WipeEdge& e) {
    if (invert) raw = 1.f - raw;
    const float field = WipeTimingField(WipeClamp01(raw), px, py, e);
    const float m = TransitionMatte(field, progress, softness, false);
    if (e.swap) {
        const F4 t = pa;
        pa = pb;
        pb = t;
    }
    F4 out = PremultMix(pa, pb, m);
    if (e.active && progress > 0.f && progress < 1.f) {
        const float reach = e.reach > 1e-6f ? e.reach : 1e-6f;
        float fade = WipeEdgeEnvelope(progress, softness, e.reach);
        const float ov = std::fabs(raw - WipeClamp01(raw)) / (1.f + e.grad_add);
        if (ov > 0.f) {
            const float f2 = 1.f - ov / reach;
            fade *= f2 < 0.f ? 0.f : f2;
        }
        if (fade > 0.f)
            out = WipeEdgeComposite(out, WipeEdgeDist(WipeTimingField(raw, px, py, e), progress, softness), px, py, e,
                                    fade);
    }
    return out;
}

struct DissolveArgs {
    float mix = 0.f;                       // 0..1
    int origin_ax = 0, origin_ay = 0;      // dst(0,0) in A coords
    int origin_bx = 0, origin_by = 0;      // dst(0,0) in B coords
};

template <class P>
void DissolveRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const DissolveArgs& args);

struct CircleWipeArgs {
    float progress = 0.f;
    float softness = 0.1f;                 // field units (0..1)
    bool invert = false;
    float cx = 0.f, cy = 0.f;              // center, render-space layer coords
    float inv_maxdist = 1.f;               // 1 / farthest-corner distance
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_ax = 0, origin_ay = 0;
    int origin_bx = 0, origin_by = 0;
    WipeEdge e;                            // border / glow / direction (defaults: none)
};

template <class P>
void CircleWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                      const CircleWipeArgs& args);

// Directional line wipe: field = normalized projection of the layer-space
// pixel onto the travel direction (host precomputes the corner projection
// range so progress 0..1 always spans the whole frame).
struct LineWipeArgs {
    float progress = 0.f;
    float softness = 0.1f;                 // field units (0..1)
    bool invert = false;
    float dx = 0.f, dy = 1.f;              // unit travel direction
    float proj_min = 0.f;                  // min corner projection
    float inv_proj_range = 1.f;            // 1 / (max - min corner projection)
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_ax = 0, origin_ay = 0;
    int origin_bx = 0, origin_by = 0;
    WipeEdge e;                            // border / glow / direction (defaults: none)
};

template <class P>
void LineWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const LineWipeArgs& args);

// Common two-input plumbing shared by every wipe shape below.
struct WipeCommon {
    float progress = 0.f;
    float softness = 0.1f;
    bool invert = false;
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_ax = 0, origin_ay = 0;
    int origin_bx = 0, origin_by = 0;
    WipeEdge e;                            // border / glow / timing gradient / direction (defaults: none)
};

// Rectangle: Chebyshev distance from center, per-axis normalized to the
// FARTHEST frame edge so field = 1 always completes the frame.
struct RectWipeArgs {
    WipeCommon c;
    float cx = 0.f, cy = 0.f;
    float inv_hx = 1.f, inv_hy = 1.f;  // 1 / farthest-edge half-extents
};
template <class P>
void RectWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const RectWipeArgs& args);

// Clock: angular sweep around center from a start angle (radians, screen coords).
struct ClockWipeArgs {
    WipeCommon c;
    float cx = 0.f, cy = 0.f;
    float start_rad = 0.f;
};
template <class P>
void ClockWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const ClockWipeArgs& args);

// Rings: cyclic bands over the corner-normalized radial field.
struct RingsWipeArgs {
    WipeCommon c;
    float cx = 0.f, cy = 0.f;
    float inv_maxdist = 1.f;  // 1 / farthest-corner distance
    float rings = 5.f;
};
template <class P>
void RingsWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const RingsWipeArgs& args);

// Stripes: cyclic bands over the line-wipe projection field.
struct StripesWipeArgs {
    WipeCommon c;
    float dx = 0.f, dy = 1.f;
    float proj_min = 0.f;
    float inv_proj_range = 1.f;
    float stripes = 8.f;
};
template <class P>
void StripesWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                       const StripesWipeArgs& args);

// Checker: staggered cells (FULL-RES grid, frame-anchored like mosaic/grain);
// even cells bloom during the first half of the transition, odd during the
// second, each as a growing cell-local box.
struct CheckerWipeArgs {
    WipeCommon c;
    float cell = 48.f;                   // cell size in FULL-RES pixels
    float inv_dsx = 1.f, inv_dsy = 1.f;  // render -> full-res coordinate scale
    int fill = 1;                        // 1 box bloom, 2 round bloom, 3 solid
};
template <class P>
void CheckerWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                       const CheckerWipeArgs& args);

// Dots: a grid of circles growing from each cell's center until they merge.
struct DotsWipeArgs {
    WipeCommon c;
    float cell = 48.f;
    float inv_dsx = 1.f, inv_dsy = 1.f;
};
template <class P>
void DotsWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const DotsWipeArgs& args);

// Diffuse: per-full-res-pixel deterministic hash noise (the classic dissolve
// pattern); frame-stable and identical CPU/GPU via mrd/noise.
struct DiffuseWipeArgs {
    WipeCommon c;
    uint32_t salt = 0;
    float inv_dsx = 1.f, inv_dsy = 1.f;
};
template <class P>
void DiffuseWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                       const DiffuseWipeArgs& args);

// Wedge: opens symmetrically around the start direction (0 at start angle,
// 1 opposite).
struct WedgeWipeArgs {
    WipeCommon c;
    float cx = 0.f, cy = 0.f;
    float start_rad = 0.f;
};
template <class P>
void WedgeWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const WedgeWipeArgs& args);

// Star: radial field shaped by an angular spike profile; clamped to 1 so the
// far corners complete exactly at progress 1.
struct StarWipeArgs {
    WipeCommon c;
    float cx = 0.f, cy = 0.f;
    float inv_maxdist = 1.f;   // 1 / farthest-corner distance
    float points = 5.f;
    float depth = 0.45f;       // spike depth 0..0.9
    float rot_rad = 0.f;
    float sharp = 1.f;         // spike-profile exponent: >1 = thin rays, <1 = fat
};
template <class P>
void StarWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const StarWipeArgs& args);

// Multi-wedge: N wedges opening simultaneously, evenly spaced around center
// (count 2 = double wedge, 4 = four wedge; count 1 = the plain Wedge).
struct MultiWedgeWipeArgs {
    WipeCommon c;
    float cx = 0.f, cy = 0.f;
    float start_rad = 0.f;
    float count = 2.f;
};
template <class P>
void MultiWedgeWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                          const MultiWedgeWipeArgs& args);

// Tiles: grid cells cascade diagonally; fill picks the per-tile animation
// (1 = box bloom, 2 = round bloom, 3 = solid flip in cascade order).
struct TilesWipeArgs {
    WipeCommon c;
    float cell = 64.f;                   // FULL-RES pixels
    float inv_dsx = 1.f, inv_dsy = 1.f;
    float inv_diag = 0.1f;               // 1 / (nx + ny - 1), host-precomputed
    int fill = 1;
};
template <class P>
void TilesWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const TilesWipeArgs& args);

// Pointillize: dots grow from cell centers in a hash-random order.
// anim: 1 = grow in order (blend of order+dot), 2 = pop in order (whole cell
// flips at its slot), 3 = grow together (all dots grow in unison).
// shape: 1 = round, 2 = square, 3 = diamond dot metric.
struct PointillizeWipeArgs {
    WipeCommon c;
    float cell = 32.f;                   // FULL-RES pixels
    float inv_dsx = 1.f, inv_dsy = 1.f;
    uint32_t salt = 0;
    int anim = 1;
    int shape = 1;
};
template <class P>
void PointillizeWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                           const PointillizeWipeArgs& args);

// FBM organic family (Plasma/Cloud/Blob/Flux — one core, different manifest
// defaults): smooth fractal-noise field over the full-res frame-anchored
// grid, contrast-expanded around 0.5 so progress 0..1 spans the frame.
// distort > 0 warps the sample position with a coarser 2-octave FBM (Flux).
struct FbmWipeArgs {
    WipeCommon c;
    float scale = 220.f;                 // base noise cell, FULL-RES pixels
    int octaves = 4;                     // 1..6 (host-clamped)
    float distort = 0.f;                 // domain-warp amplitude, FULL-RES px
    uint32_t salt = 0;
    float inv_dsx = 1.f, inv_dsy = 1.f;
};
template <class P>
void FbmWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                   const FbmWipeArgs& args);

// Cellular family (one core, two flavors): Worley feature-point field on the
// full-res grid. Mode 1 (Bubble) grows discs from each feature point (F1);
// mode 2 (Cellular) reveals cell interiors first and the walls last
// (1 - (F2-F1), which is 0 deep inside cells and 1 on the boundaries).
struct CellularWipeArgs {
    WipeCommon c;
    float cell = 96.f;                   // feature spacing, FULL-RES pixels
    uint32_t salt = 0;
    int mode = 2;                        // 1 = F1 discs, 2 = edge walls
    int metric = 1;                      // 1 round, 2 square, 3 diamond cells
    float inv_dsx = 1.f, inv_dsy = 1.f;
};
template <class P>
void CellularWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                        const CellularWipeArgs& args);

// Weave: warp/weft threads interlock per crossing cell — cells of even
// (col+row) parity carry the "vertical" thread, odd the "horizontal" one,
// like an over-under basket weave. The whole pattern is rotated by Angle:
// coordinates are rotated about the frame center host-side (cos/sin
// precomputed — the field stays trig-free), and thread positions normalize
// against the rotated corner extents so 100% completes at any angle.
struct WeaveWipeArgs {
    WipeCommon c;
    float band = 48.f;                   // thread width, FULL-RES pixels
    float inv_dsx = 1.f, inv_dsy = 1.f;
    float cos_r = 1.f, sin_r = 0.f;
    float cx = 0.f, cy = 0.f;            // FULL-RES frame center
    float x_min = 0.f, inv_x_range = 1.f;  // rotated-extent normalization
    float y_min = 0.f, inv_y_range = 1.f;
};
template <class P>
void WeaveWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const WeaveWipeArgs& args);

// Moire: interference of two ring fields around slightly separated centers
// (product of cosines over corner-normalized radii). Trig field — shares the
// documented atan2/cos parity budget.
struct MoireWipeArgs {
    WipeCommon c;
    float c1x = 0.f, c1y = 0.f;          // render-space layer coords
    float c2x = 0.f, c2y = 0.f;
    float freq = 14.f;                   // ring pairs across the frame radius
    float inv_maxdist = 1.f;             // 1 / farthest corner from Center
};
template <class P>
void MoireWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const MoireWipeArgs& args);

}  // namespace mrd
