// mrd_core: the gather-filter engine — Tier-1 blurs/filters whose output
// pixel is a weighted gather over a neighborhood of the source.
//
// One per-pixel function, an op code and a parameter vector (p[32], i[4],
// salt), like the color-op engine; host decode precomputes everything that is
// not per pixel (directions, radii, falloff coefficients, preset matrices).
// Taps use the warp engine's edge policy on the checked-out source (hosts pad
// by the op's reach, so the checkout covers every tap that can land in the
// layer): Transparent (outside taps are empty; results grow past the layer)
// or Hold (outside taps clamp — "Repeat Edge Pixels"; hosts clip the output
// to the layer). Continuous taps are the warp engine's premultiplied bilinear
// (mrd::WarpSample); averages are premultiplied — transparent neighbors never
// bleed color — and return straight color.
// GPU mirror: core/kernels/mrd_gather_device.h (statement-for-statement).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include "mrd/image.h"
#include "mrd/warp.h"

namespace mrd {

enum GatherOp : int {
    // p0,p1 unit step (render px); p2..p5 widths r,g,b,a (render px, the blur
    // module's width semantics); i0 filter (1 gauss, 2 triangle, 3 box);
    // i1 taps each side.
    kGatherDirectional = 1,
    // p0,p1 center (layer render px); p2,p3 scale start/end; p4,p5 rotation
    // start/end (rad); p6,p7 shift start; p8,p9 shift end (render px);
    // i0 samples (>= 1). Averages the source through the transforms
    // interpolated from start to end.
    kGatherMotion = 2,
    // i0 radius (render px); i1 1 = circle, 0 = square; i2 1 = alpha too
    // (else the center alpha). Exact per-channel median (upper median).
    kGatherMedian = 3,
    // p0..p24 5x5 weights (row-major, correlation: tap (x+i-2, y+j-2) uses
    // p[j*5+i]); p25 scale; p26 offset; i0 1 = straight RGB (alpha kept),
    // 2 = premultiplied (alpha convolved); i1 1 = absolute value.
    kGatherConvolve = 4,
    // i0 radius (render px, circle); p0 spatial coefficient 1/(2 sigma_s^2);
    // p1 range coefficient 1/(2 sigma_r^2) over straight RGBA distance.
    kGatherBilateral = 5,
    // i0 reach (render px, >= 1); p0 diffuse threshold, p1 edge threshold,
    // p2 grain amplitude (value units); i1 1 result, 2 show edges; salt.
    // Four symmetric reference taps at a hashed distance/angle per pixel
    // replace a flat pixel with their average (f3kdb-style debanding).
    kGatherDeband = 6,
    // Iris bokeh: i0 reach R (render px, <= kGatherMaxDefocusRadius), i1 iris
    // points (< 3 = round); p0..p3 radius per channel r,g,b,a (render px);
    // p4 iris rotation (rad), p5 roundness 0..1 (polygon -> circle); p6 gamma
    // (averages v^g, 1 = off), p7 boost threshold, p8 boost gain (in the gamma
    // domain); p9 ring inner fraction (0 = solid disc), p10 rim brightness;
    // p11 cat's eye (mechanical vignetting) strength, p12,p13 frame center
    // (layer render px), p14 1 / frame half-diagonal. Premultiplied, AA'd edges.
    kGatherDefocus = 7,
    // Radial light rays (light added over the source, premultiplied "over"):
    // each pixel gathers extracted light from i0 samples on its segment toward
    // the center p0,p1 (layer render px), spanning p2 (0..1) of the distance,
    // weighted exp(-p6 * t). Extract i1: 1 highlights (knee: p3 threshold,
    // p4 knee; colored by the source), 2 edges (Sobel |grad luma*alpha| x p10,
    // minus p3). p5 intensity, p7..p9 tint, p15 > 0.5 = glow only.
    kGatherRays = 8,
    // Star glints + optional dispersed halo: i0 rays (2..16, evenly spaced from
    // rotation p1), i1 samples per ray at step p0 (render px, <= 0.5), taper
    // (1 - s/m)^p5; extract highlights (p2 threshold, p3 knee). Each ray keeps
    // a smooth max of its tapered hits, (sum x^8)^(1/8) per channel (exact for
    // a point light, bounded on extended bright areas, continuous); rays add.
    // i3 color: 1 source x tint (p6..p8), 2 rainbow by distance (p9 cycles,
    // p10 phase). Halo when i2 > 0 (samples): the same smooth max over a thin
    // ring of radius p11 (render px) per channel scaled by (1 - p13, 1,
    // 1 + p13), strength p12. p4 intensity, p15 > 0.5 = glow only.
    kGatherGlint = 9,
    // Film damage. p0,p1 shake (render px), p2 flicker gain; scratches: i0 count
    // (<= 8), p3 opacity, p4 width (full-res px), p5 > 0 light / < 0 dark,
    // p6..p13 x positions (full-res layer px; hidden ones far away); dust: p14
    // opacity, p15 speck size (full-res px), p16 density, p17 light fraction;
    // hairs: i1 count (<= 4), p18 opacity, p19 width, p24 length (full-res px);
    // stains: p22 opacity, p23 size (full-res px), i2 stain salt; p20,p21 layer
    // size (full-res px). salt = per-frame randomness.
    kGatherFilmDamage = 10,
    // VHS. p0 tracking amplitude (render px), p1 tracking scale (rows); band:
    // p2 center (0..1 of frame height), p3 height (0..1), p4 strength; head
    // switch: p5 height (0..1), p6 skew (render px); chroma: p7 shift (render
    // px), p8 smear (render px), i0 smear taps; p10 snow, p11 saturation;
    // p12 frame height (render px); salt = per-frame.
    kGatherVHS = 11,
    // TV damage. p0 roll (render px), p1 frame height (render px); sync wobble:
    // p2 amplitude (render px), p3 cycles per frame, p4 phase; p5 RGB split
    // (render px); bars: p6 amount, p7 count, p8 phase; p9 snow; p10 scanline
    // darkness; p11 saturation; p12 picture fade to black (bars and snow stay;
    // 0 = none); salt = per-frame.
    kGatherTVDamage = 12,
    // Digital damage on layer-aligned blocks of p4 render px: p0 corruption
    // density; weights p5 shift, p6 pixelize, p7 color, p8 noise (cumulative
    // choice); p1 shift reach (blocks); p2 color quantize levels; p3 row tear
    // probability, p9 tear reach (render px); salt = per-frame.
    kGatherDigitalDamage = 13,
    // JPEG damage: the pixel's layer-aligned 8x8 block of cells (p0 render px
    // per cell, may be fractional; nearest-pixel cell samples) -> YCbCr ->
    // orthonormal DCT-II (separable) -> band scales (p2 low: u+v < 2, p3 mid:
    // < 6, p4 high) -> quantize with the Annex-K tables scaled by the quality
    // factor p1 (S = 5000/q or 200 - 2q) -> optional per-block decode errors
    // (hash < p5: DC and one AC coefficient kicked by +-p6) -> inverse DCT at
    // the pixel's cell. salt = error re-roll key.
    kGatherJpeg = 14,
    // Lens flare (light added over the source). p0,p1 light, p2,p3 flare
    // center (layer render px); p4 brightness; p5 scale (render px); p6..p8
    // tint; glow p9 size, p10 intensity; streak p11 length, p12 thickness,
    // p13 intensity, p14 angle; rays p15 count, p16 intensity, p17 length,
    // p18 rotation; halo p19 radius, p20 width, p21 intensity, p22 dispersion;
    // ghosts i0 count (<= 16), p23 intensity, p24 size, p25 spread, i1 iris
    // points (< 3 round), p26 softness, p27 rotation (sizes x p5); salt =
    // ghost layout; p28 > 0.5 glow only.
    kGatherLensFlare = 15,
    // Spotlights (multiply the source): i0 lights (1..2); light k at 13k:
    // P (x, y, z; render px, z above the plane), unit axis (3), cos inner,
    // cos outer, intensity, r, g, b, reference distance d0; p26..p28 ambient
    // rgb, p29 distance falloff exponent. Lambert on the plane, normalized so
    // the aim point receives `intensity`.
    kGatherSpotlight = 16,
    // Hotspots (light added over the source): i0 count (<= 4); spot k at 7k:
    // x, y (layer render px), sigma (render px), intensity, r, g, b; p28 core
    // strength; p29 > 0.5 glow only.
    kGatherHotspots = 17,
    // Muzzle flash (light over the source). p0,p1 center (layer render px),
    // p2 size (render px), p3 direction (rad), p4 forward stretch, i0 rays,
    // p6 ray randomness, p7 ray width (rad), p8 intensity, p9 core size (x
    // size); colors inner p10..12, mid p13..15, outer p16..18; salt = this
    // frame's flash; i1 0 = no flash this frame; p19 > 0.5 glow only.
    kGatherMuzzleFlash = 18,
    // Bokeh lights (light over the source): cells p0 (full-res px) hold a
    // bokeh at probability p1; radius p2 (full-res px) x (1 +- p3 variation,
    // capped at the cell); i0 iris blades (< 3 round), p4 blade rotation, p5
    // edge softness (fraction of the radius, at least one render px), p6 rim;
    // colors p7..9 / p10..12 mixed per bokeh, p13 warm/cool jitter; p14
    // intensity, p15 twinkle, p16 twinkle phase (cycles); p17,p18 drift
    // (full-res px); salt layout; p19 > 0.5 glow only.
    kGatherBokeh = 19,
    // Star field: two layers of cells p0, p1 (full-res px), probability p2;
    // star sigma p3 (full-res px; widened to half a render px with its energy
    // kept); brightness = hash^p4; p5 intensity; p6 color temperature spread;
    // p7 twinkle, p8 twinkle phase (cycles); nebula p9 amount, p10 size
    // (full-res px), p11..13 tint, i1 nebula salt; p14,p15 drift (full-res
    // px); i0 1 add over the layer, 2 sky (opaque, replaces the layer); salt.
    kGatherStarField = 20,
    // Light leaks: i0 blobs (<= 4) at p[4k..4k+3] = center x, y (layer render
    // px), radius x, y (render px); colors p16..18 / p19..21 mixed per blob;
    // p22 intensity; p23 > 0.5 screen (else add); organic breakup p24 amount,
    // p25 size (full-res px), p26,p27 offset (full-res px); salt.
    kGatherLightLeaks = 21,
    // Flashbulbs: i0 live flashes (<= 6) at p[4k..4k+3] = x, y (layer render
    // px), sigma (render px), strength (already decayed); p24 exposure pop
    // gain on the source, p25..27 color, p28 core; p29 > 0.5 glow only.
    kGatherFlashbulbs = 22,
    // Caustics: a height field of i0 (3..16) traveling sine waves, base
    // wavelength p0 (full-res px) x (1 +- p12 variation), directions p13 +-
    // p14 x pi, phase advanced by p1 (cycles, per-wave speeds); each wave's
    // amplitude makes its curvature 1/sqrt(n). Brightness is the refracted
    // light's magnification 1 / |det(I + p2 H)| (H the analytic Hessian, p2
    // focus), raised to p3 and capped at p4; p5 intensity, p6..8 tint; i1 1
    // adds the light above 1, 2 multiplies the source by (ambient p9 + light);
    // p10,p11 drift (full-res px); salt.
    kGatherCaustics = 23,
    // Infinite zoom (Droste): copies of the source scaled by exp(p2 (k - p3))
    // and turned by p4 (k - p3) about (p0, p1) (layer render px), k = -i0..i0
    // (i0 <= 12); p2 = ln(copy scale) < 0 so larger k is smaller; p3 the zoom
    // phase in copies ([0, 1): seamless). Premultiplied over, front to back:
    // i1 0 = smaller copies in front, 1 = larger in front. Edges: the op's.
    kGatherInfiniteZoom = 24,
    // Streaks (light over the source): op 2's transform chain (p0..p9, i0
    // samples) run on the bright extract of the source — straight luma knee
    // p10 threshold / p11 knee, the pixel's color scaled by knee(l)/l — then
    // averaged; x p12 intensity x tint p13..15; p16 > 0.5 glow only.
    kGatherStreaks = 25,
    // Sparkles: cells p0 (full-res px) hold a sparkle with probability p1 at
    // a hashed spot; i0 points (4 or 8) rays of length p2 x (0.5..1) (full-res
    // px, <= the cell) and half-width p3, turned by p10, plus a core p15 x p3;
    // twinkle: brightness = max(0, sin(2 pi (p5 + hash)))^p6 x p4; nothing past
    // L + 5 core sigma (so the pad bounds the bright-area read); tint
    // p7..9, or p11 > 0.5 a hashed hue at saturation p12; p13 > 0 weights each
    // sparkle by smoothstep(p13 - 0.1, p13 + 0.1) of the source luma at its
    // center (bright areas only); p14 > 0.5 glow only; salt.
    kGatherSparkles = 26,
    // Dust: dust specks and hairs on three pseudo-depth layers (cells p0 x
    // 0.6 / 1 / 1.6, full-res px; probability p1; radius p2; hair fraction p3,
    // hair length p4; drift p5,p6 x 0.4 / 1 / 1.8 (full-res px, already x time);
    // flicker p7 at phase p8; AA width p9 (full-res px)); coverage x p10
    // opacity toward the dark color p11..13 (i0 1), light color p14..16 (i0 2)
    // or either by hash (i0 3), hue-varied by p17; salt.
    kGatherDust = 27,
    // Film strip: frame p0 x p1 (full-res px); margins p2 each side hold
    // sprocket holes p3 x p4 every p5 with corner radius p6; the film slips by
    // p7 (roll, full-res px) with a frame line of height p8 between frames
    // (i1 1); gate weave shifts the picture by p9,p10; film base p11..13;
    // holes transparent (i0 1) or p14..16 (i0 2); AA p17.
    kGatherFilmStrip = 28,
    // Grunge: stains (value-noise fbm at cell p0, i0 octaves, smoothstep p2 +
    // p3, x p1, tinted p4..6), grime (fbm cell p7 darkening x p8), flecks
    // (dust layer: cell p9, density p10, radius p11, x p12), scratches
    // (columns p13 wide, probability p14, width p15, x p16); AA p17; salt.
    kGatherGrunge = 29,
    // Film burn (film not at speed): warm light bleeding in from the frame
    // edges (i0 1 left, 2 right, 3 both) — p2 width, p3 intensity, hot color
    // p4..6 to outer color p7..9, broken up by noise (cell p10, evolution p11);
    // sprocket holes (margin p12, hole p13 x p14, pitch p15, roll p16) on the
    // bled side(s); specks (density p18, radius p19, x p20, per-frame salt);
    // grain p21; frame p0 x p1; AA p17.
    kGatherFilmBurn = 30,
    // Laser beam (light over the source): a bolt on the segment from p0,p1 to
    // p2,p3 (layer render px) with its head at fraction p4 of the path and
    // length p5 (fraction); width = p6 (core) / p7 (glow) render px at the
    // source, x p12 at the target (perspective); glow p8 x color p9..11, core
    // p13; p14 > 0.5 glow only.
    kGatherLaser = 31,
    // Aurora (light over the source): a curtain hanging from the Catmull-Rom
    // curve through p0..p7 (4 points, layer render px, x increasing), rippled
    // by p8 (render px) at wavelength p9 (render px) with phase p10; rays rise
    // p11 (render px) above it, folded by noise (cell p12 render px, phase
    // p13); colors p14..16 (bottom) to p17..19 (top); intensity p20; salt.
    kGatherAurora = 32,
    // Prism lens: around p0,p1 (layer render px) a clear center of radius p2;
    // beyond it i0 facets (angle p3) each show the source shifted outward by
    // p4 (render px) along the facet's direction, R/G/B by (1 -+ p5); facet
    // edges soften over p6 (radians); mixed by p7.
    kGatherPrismLens = 33,
    kGatherZap = 34,
    kGatherFilmLook = 35,
    kGatherSensorGrain = 36,
    kGatherPixelSort = 37,
    kGatherPaint = 38,
    kGatherStoneTile = 39,
    kGatherDeinterlace = 40,
    kGatherPixelMosh = 41,
    kGatherRamp = 42,
    // Multi-point gradient: i1 points (2..6; point k at p[5k], p[5k+1], layer
    // render px, color p[5k+2..4]) blended by inverse-distance weights
    // 1 / (d^2 + 1)^(q/2) (d in full-res px, q = i2 / 100; taken relative to
    // the nearest point, so they never all underflow); +/- p31 dither; then
    // over the source by opacity p30 in mode i3 (0 normal: premultiplied over,
    // alpha grows; 1 multiply, 2 screen, 3 add, 4 overlay: the layer's
    // colors change, its alpha is kept).
    kGatherPoints = 43,
    // The Moon: a sphere at p0,p1 (layer render px) of radius p2 (render px;
    // p25 the full-res radius: the face's features are in full-res px) lit by
    // the unit sun vector p3..p5 (x right, y down, z toward the viewer) with
    // the Lommel-Seeliger law 2 mu0 / (mu0 + mu), + earthshine p12 x 0.15;
    // albedo = tint p6..8 x maria (fbm, amount p9) x craters (two octaves of
    // hashed rimmed bowls, p10) x detail noise (p11) on lunar coordinates
    // (atan2, asin of the normal turned by cos p22 / sin p23); hazed toward
    // p19..21 by p18; antialiased over the source (i0 1: over transparency),
    // then a halo outside the disc, p13 x exp(-(r - 1) R / p14) in p15..17,
    // scaled by the lit fraction (1 + p5) / 2; salt = the face.
    kGatherMoon = 44,
    // Diffuse: each pixel takes the source pixel at a hashed whole-pixel offset
    // within p0 x p1 (render px, max per axis); the hash grid is the pixel's
    // full-res position (inv_ds), salt = the scramble. i0 1 = a square area,
    // 2 = a disc (uniform).
    kGatherDiffuse = 45
};

inline constexpr int kGatherMaxMedianRadius = 15;  // (2r+1)^2 taps on the stack
inline constexpr int kGatherMaxDefocusRadius = 64;

struct GatherArgs {
    int op = 0;
    int i[4] = {0, 0, 0, 0};
    uint32_t salt = 0;
    float p[32] = {0};
    WarpEdge edge = WarpEdge::Transparent;  // Transparent or Hold
    float layer_x0 = 0.f, layer_y0 = 0.f;   // layer coords of dst(0,0) (render px)
    float inv_dsx = 1.f, inv_dsy = 1.f;     // render -> full-res
    int origin_x = 0, origin_y = 0;         // src coord of dst(0,0)
};

// Same weights as mrd::BlurWeight (restated with the op's int filter code).
inline float GatherBlurWeight(int k, float width, int filter) {
    const float ak = (float)(k < 0 ? -k : k);
    if (filter == 1) {
        const float sigma = width * 0.5f > 1e-3f ? width * 0.5f : 1e-3f;
        const float t = ak / sigma;
        return std::exp(-0.5f * t * t);
    }
    if (filter == 2) {
        const float w = 1.f - ak / (0.5f * width + 1.f);
        return w > 0.f ? w : 0.f;
    }
    const float w = 0.5f * width - ak + 1.f;
    return w < 0.f ? 0.f : (w > 1.f ? 1.f : w);
}

// Order-preserving float <-> uint key (radix select on the GPU; the CPU uses
// the same order via nth_element on the floats themselves).
inline uint32_t GatherKey(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return (u & 0x80000000u) ? ~u : (u | 0x80000000u);
}

// dst(x, y) for the op (x, y = dst pixel).
template <class P>
F4 GatherPixel(const ConstView<P>& src, const GatherArgs& a, int x, int y);

template <class P>
void GatherRender(const ConstView<P>& src, const View<P>& dst, const GatherArgs& args);

// Sparkles (op 26) with a Matte (the catalog's optional input): each
// sparkle is weighted by the matte at its center (bilinear, transparent
// outside; mchan 1 premultiplied luma, 2 alpha; clamped to 0..1), so
// sparkles appear only where the matte is on — whole, never cut by its edge.
// (mox, moy) = the matte index of dst(0, 0). Device mirror: MrdSparklePixel
// in core/kernels/mrd_gather_device.h (MrdSparklesMatte).
template <class P>
void SparklesMatteRender(const ConstView<P>& src, const ConstView<P>& matte, const View<P>& dst,
                         const GatherArgs& args, int mchan, int mox, int moy);

// Edge rays (op 8, i[1] == 2) with a Matte (the catalog's optional input):
// each ray tap's edge strength m is scaled by the matte at that tap (integer
// tap, transparent outside) — mtype 1 Scale: its premultiplied luma, 2 Color:
// its premultiplied rgb per channel (colorizes the rays by region). Values
// below 0 count as 0; above 1 brighten. matte(0, 0) sits at layer (mx0, my0).
// Device mirror: core/kernels/mrd_raysmatte_device.h (MrdEdgeRaysMatte).
template <class P>
F4 RaysMattePixel(const ConstView<P>& src, const ConstView<P>& matte, const GatherArgs& a, int mtype, float mx0,
                  float my0, int x, int y);

template <class P>
void RaysMatteRender(const ConstView<P>& src, const ConstView<P>& matte, const View<P>& dst, const GatherArgs& args,
                     int mtype, float mx0, float my0);

}  // namespace mrd
