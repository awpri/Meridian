// mrd_core: the relief & screen engine (Tier-4 emboss and halftone families).
//
//   P   = blur(premultiply(bumps))             bumps = the Bumps layer, else the
//                                              source; separable gaussian, radius
//                                              r; the plane covers dst + bd px
//   then per mode, reading P around the pixel:
//     kReliefEmboss   h = luma(P); n = normalize(-gx dh, -gy dh, 1) (central
//                     differences scaled to full-res slopes x Bump Height);
//                     Lambert normalized so a flat surface keeps the source
//     kReliefShiny    + Blinn-Phong specular above the flat surface's level
//     kReliefDistort  the source sampled through the relief as a lens, + emboss
//     kReliefGlass    per-channel lens offsets (prismatic split) + emboss + specular
//     kReliefHalftone one layer-anchored screen (cell, angle): each cell reads P
//                     at its center; Euclidean dots of the cell's darkness (round
//                     dots, a checkerboard at 50%, round holes above), box-
//                     filtered radially over one render px; ink over paper
//     kReliefHalftoneColor  CMY / CMYK screens at +15 / +75 / +0 / +45 deg (or
//                     additive RGB dots on black), each from its own cell center
//     kReliefRings    concentric rings about a center; each ring's line is as
//                     wide as the local darkness (P at the pixel)
//     kReliefLines    up to 4 line screens, each fading in over its own tone
//                     range (etching, crosshatch, sketch); optional hand-drawn
//                     strokes (per-stroke jitter across the line) and dark
//                     outlines from the plane's luma gradient
//     kReliefCartoon  the plane's color posterized into levels, with the same
//                     outlines drawn over it
//     kReliefChroma   lens offsets move only the chrominance: luma stays put,
//                     Cb and Cr are read at their own offsets
//     kReliefLensBlur the source averaged along the normal's tilt, from -D to +D
//     kReliefEdges    edge detection on the plane's luma slope g (central
//                     differences, full-res): 1 double (|grad |g||: two strands
//                     per edge), 2 directional (|g| (|g.n|/|g|)^pow for edges
//                     running along cs[0], sn[0]), 3 colorize (hue from the
//                     slope's angle); x edge_gain, in the ink color (kinds 1, 2)
//                     or the hue (3), replacing or added over the source
//     kReliefMatte    the plane's alpha (or premultiplied luma) through levels
//                     [lo[0], hi[0]] (blur + levels = feather / choke / spread),
//                     optionally inverted; replaces or multiplies the source
//                     alpha, or shows the matte as gray
//     kReliefFog      depth = the plane's straight luma (optionally inverted);
//                     fog = linear (near..far) or exponential (density past
//                     near) x amount, mixed toward the ink color
//     kReliefDepthBlur depth as for fog; circle of confusion R = zmax x
//                     clamp((|d - focus| - dof) / range); the source gathered at
//                     `samples` Vogel-disk points within R (bilinear), weighted by
//                     the kernel (1 gaussian, 2 disc, 3 polygon iris of zblades
//                     turned by zrot, 4 ring) and by whether each tap's own CoC
//                     reaches the pixel (sharp areas don't bleed); zgamma > 1
//                     averages in a gamma domain; the blur fades in over the
//                     first pixel of CoC (continuous focus edge); zshow 2 = CoC map, 3 = in-focus
//                     zone tinted with the ink color. zkind 5 (Edge Blur): R = zmax x
//                     smoothstep(edge_thr, edge_thr + edge_soft, edge_gain x |grad luma|) of
//                     the plane (slope scaled by gx, gy), gaussian weights, no per-tap CoC
//                     gating (the edge band blurs its surroundings in)
//     kReliefDenoise  the (bilateral) plane blended into the source in YCbCr —
//                     luma by amt_l, chroma by amt_c — except on edges (the
//                     plane's slope through the outline smoothstep); show_matte
//                     shows the edge mask
//     kReliefBeauty   a skin mask (CbCr distance to the skin color / chroma
//                     range, x a soft luma window lo[0]..hi[0]) drives smoothing
//                     toward the plane (amt_l), brightness and warmth
//     kReliefRelight  normal from the plane (as emboss); up to two colored 3-D
//                     point lights (layer render px, height z) with inverse-
//                     square-ish falloff, Blinn specular, ambient
// The lens modes (distort, glass, chroma, lens blur) read the source at
// D x k_c x n.xy per channel c (glass: k = 1 - chroma, 1, 1 + chroma); with
// ambient 1 and no specular they are pure refraction. The plane can also come
// from an evolving FBM noise field instead of a layer (lens_noise).
// range > 0 makes the smoothing a separable bilateral (weights x a gaussian
// of the premultiplied color distance to the pass's center value).
//
// Bumps outside their layer have height 0 (layer edges emboss; plane_hold = 1 repeats the edge pixel instead).
// Displaced reads hold the source's edge pixels; the output never grows past the source layer.
// Straight in / straight out. GPU mirror: core/kernels/mrd_relief_device.h
// (MrdReliefH, MrdReliefV, MrdReliefComposite) — same statements, same order.
#pragma once
#include <cmath>
#include <cstdint>

#include "mrd/image.h"

namespace mrd {

enum ReliefMode : int {
    kReliefEmboss = 1,
    kReliefShiny = 2,
    kReliefDistort = 3,
    kReliefGlass = 4,
    kReliefHalftone = 5,
    kReliefHalftoneColor = 6,
    kReliefRings = 7,
    kReliefLines = 8,
    kReliefCartoon = 9,
    kReliefChroma = 10,
    kReliefLensBlur = 11,
    kReliefEdges = 12,
    kReliefMatte = 13,
    kReliefFog = 14,
    kReliefDepthBlur = 15,
    kReliefDenoise = 16,
    kReliefBeauty = 17,
    kReliefRelight = 18
};

struct ReliefArgs {
    int mode = kReliefEmboss;
    int gray = 0;                   // 1: output the gray relief (0.5 x shade + spec), src alpha
    int r = 0;                      // blur radius (render px), both axes
    int bd = 1;                     // plane border around dst (render px, >= 1)
    float wx = 0.f, wy = 0.f;       // gaussian widths (GatherBlurWeight: sigma = width / 2)
    float gx = 1.f, gy = 1.f;       // central-difference -> slope scale (per axis)
    float lx = 0.f, ly = -0.7071f, lz = 0.7071f;  // unit light direction (toward the light)
    float hx = 0.f, hy = -0.3827f, hz = 0.9239f;  // unit Blinn half vector (light + view)
    float ambient = 0.25f;          // shade = ambient + (1 - ambient) x lambert / lz
    float ks = 0.f, shin = 20.f;    // specular strength, exponent
    float spec_flat = 0.f;          // hz^shin: the flat surface's specular (subtracted)
    float sr = 1.f, sg = 1.f, sb = 1.f;  // highlight color
    float disp = 0.f;               // lens offset (render px) at unit normal tilt
    float kr = 1.f, kg = 1.f, kb = 1.f;  // per-channel lens scale (chroma: kb -> Cb, kr -> Cr)
    int samples = 8;                // lens blur taps along the normal (>= 2)
    // Noise lens (replaces the layer as the plane source): evolving FBM at the
    // full-res layer position, cell noise_cell (full-res px), octaves, evolution.
    int lens_noise = 0;
    float noise_cell = 100.f, noise_evo = 0.f;
    int noise_oct = 3;
    uint32_t noise_salt = 0;
    float inv_dsx = 1.f, inv_dsy = 1.f;  // render -> full-res (noise lens)
    // Screens (halftone modes): layer-anchored, render px.
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    float cell = 8.f;                      // screen period (render px)
    float cs[4] = {1.f, 1.f, 1.f, 1.f}, sn[4] = {0.f, 0.f, 0.f, 0.f};  // screen angles
    int screens = 1;                // color halftone: 3 CMY, 4 CMYK; -3 additive RGB
    float ink[3] = {0.f, 0.f, 0.f}, paper[3] = {1.f, 1.f, 1.f};
    float ring_x = 0.f, ring_y = 0.f;  // rings center (layer render px)
    float range = 0.f;              // bilateral range sigma (0: plain gaussian)
    // Lines (screens = count, cs/sn angles, cell = period): screen k's line
    // width grows from 0 to lw (fraction of the period) as the darkness goes
    // lo[k] -> hi[k]; strokes of stroke_len (render px, 0 = continuous) are
    // offset across the line by up to +-jitter/2 periods (seeded by salt).
    float lo[4] = {0.f, 0.f, 0.f, 0.f}, hi[4] = {1.f, 1.f, 1.f, 1.f};
    float lw = 0.5f, stroke_len = 0.f, jitter = 0.f;
    uint32_t salt = 0;
    // Outlines (lines, cartoon): coverage = smoothstep(thr, thr + soft,
    // edge_gain x |grad luma(P)|) with the slope scaled by gx, gy.
    float edge_gain = 0.f, edge_thr = 0.3f, edge_soft = 0.4f;
    int edge_kind = 1;              // edges: 1 double, 2 directional, 3 colorize
    float edge_pow = 1.f;           // directional selectivity
    float hue = 0.f;                // colorize hue offset (turns)
    int edge_add = 0;               // edges: 1 = add over the source
    int matte_luma = 0;             // matte: 1 = premultiplied luma instead of alpha
    int matte_invert = 0, matte_multiply = 0, show_matte = 0;
    int fog_kind = 1;               // fog: 1 linear, 2 exponential
    int depth_invert = 0;
    float fog_near = 0.f, fog_far = 1.f, fog_density = 3.f, fog_amount = 1.f;
    int zkind = 1, zblades = 6, zshow = 1;
    float zfocus = 0.5f, zdof = 0.05f, zrange = 0.5f, zmax = 8.f;  // zmax render px (<= bd - 2)
    float zrot = 0.f, zgamma = 1.f;
    float amt_l = 1.f, amt_c = 1.f;         // denoise / beauty amounts
    float skin_cb = -0.08f, skin_cr = 0.1f, skin_range = 0.08f;
    float bright = 0.f, warmth = 0.f;       // beauty, in the skin mask
    int nlights = 1;                        // relight: 1 or 2
    float lp[2][3] = {{0.f, 0.f, 100.f}, {0.f, 0.f, 100.f}};  // positions (render px)
    float lc[2][3] = {{1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}};      // color x intensity
    float lfall = 500.f;                    // falloff distance (render px)
    int levels = 0;                 // cartoon posterize levels (< 2: off)
    float poster_soft = 0.1f;       // step softness (fraction of a level)
    int has_bumps = 0;              // 0: the source is the relief map
    // 1: the plane reads past the edge of its source (the bumps / depth layer, or the source itself) as the nearest
    // edge pixel instead of as transparent black. Smoothing (r > 0) then keeps a flat plane flat to the last pixel,
    // and the depth blur's gating taps past the border see the depth of the edge pixel their color comes from. 0 (the
    // default, every effect but MRD Z Defocus) is the original behavior: the plane fades to 0 across the border.
    int plane_hold = 0;
    int origin_x = 0, origin_y = 0;    // src coord of dst(0,0)
    int origin2_x = 0, origin2_y = 0;  // bumps coord of dst(0,0)
};

// Height of a premultiplied plane value: Rec.709 luma (= straight luma x alpha).
inline float ReliefHeight(const F4& p) { return 0.2126f * p.r + 0.7152f * p.g + 0.0722f * p.b; }

// bumps may be empty (w == 0) when has_bumps is 0 — the source is used.
template <class P>
void ReliefRender(const ConstView<P>& src, const ConstView<P>& bumps, const View<P>& dst,
                  const ReliefArgs& a);

}  // namespace mrd
