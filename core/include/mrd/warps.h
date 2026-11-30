// mrd_core: Tier-3 warp map functions (inverse maps: output layer point ->
// source layer point, render px). Each has a GPU mirror in its effect's
// .kernel (sync comments there) — keep float expression ORDER identical.
// Host-side decode precomputes every trig value that doesn't vary per pixel,
// so maps that don't need per-pixel trig hold the tight parity budget.
#pragma once
#include <cmath>

#include "mrd/noise.h"
#include "mrd/warp.h"

namespace mrd {

// ---------------------------------------------------------------- transform
// Forward: out = position + R*K*S*(src - anchor). Inverse (per pixel):
// src = anchor + M*(out - position), M = (R*K*S)^-1 precomputed host-side.
struct TransformWarpArgs {
    WarpCommon c;
    float ax = 0.f, ay = 0.f;        // anchor (source layer px)
    float px = 0.f, py = 0.f;        // position (output layer px)
    float m00 = 1.f, m01 = 0.f, m10 = 0.f, m11 = 1.f;
};
inline void MapTransform(const TransformWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float dx = lx - a.px, dy = ly - a.py;
    *sx = a.ax + a.m00 * dx + a.m01 * dy;
    *sy = a.ay + a.m10 * dx + a.m11 * dy;
}

// ---------------------------------------------------------------- vortex
// Twist angle theta(r) = twist * (1 - r/R)^2 inside R (+ offset everywhere);
// the source is the output point rotated by -theta about the center.
struct VortexWarpArgs {
    WarpCommon c;
    float cx = 0.f, cy = 0.f;
    float inv_radius = 0.01f;        // 1 / R (render px)
    float twist = 0.f;               // radians at the center
    float offset = 0.f;              // radians, whole image
};
inline void MapVortex(const VortexWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float dx = lx - a.cx, dy = ly - a.cy;
    const float r = std::sqrt(dx * dx + dy * dy);
    float t = 1.f - r * a.inv_radius;
    t = t < 0.f ? 0.f : t;
    const float th = a.twist * t * t + a.offset;
    const float cs = std::cos(th), sn = std::sin(th);
    *sx = a.cx + cs * dx + sn * dy;
    *sy = a.cy - sn * dx + cs * dy;
}

// ---------------------------------------------------------------- waves
// Up to two sine wave sets (Waves = 1, Waves 2 = 2). Phase is along the travel
// direction in FULL-RES px (preview-stable); displacement along `n`
// (perpendicular = transverse, or the travel direction = longitudinal).
struct WavesWarpArgs {
    WarpCommon c;
    int count = 1;
    float dx[2] = {1.f, 0.f}, dy[2] = {0.f, 1.f};  // unit travel direction
    float nx[2] = {0.f, 1.f}, ny[2] = {1.f, 0.f};  // unit displacement direction
    float k[2] = {0.05f, 0.05f};                   // radians per full-res px
    float phase[2] = {0.f, 0.f};                   // radians
    float amp[2] = {10.f, 10.f};                   // RENDER px
    float inv_dsx = 1.f, inv_dsy = 1.f;
};
inline void MapWaves(const WavesWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float fx = lx * a.inv_dsx, fy = ly * a.inv_dsy;
    float ox = 0.f, oy = 0.f;
    for (int i = 0; i < a.count; ++i) {
        const float u = fx * a.dx[i] + fy * a.dy[i];
        const float d = a.amp[i] * std::sin(u * a.k[i] + a.phase[i]);
        ox += a.nx[i] * d;
        oy += a.ny[i] * d;
    }
    *sx = lx + ox;
    *sy = ly + oy;
}

// ---------------------------------------------------------------- puddle
// Concentric radial waves around a center, windowed between inner/outer
// radii (full-res px) with smooth shoulders.
struct PuddleWarpArgs {
    WarpCommon c;
    float cx = 0.f, cy = 0.f;          // render px
    float inv_dsx = 1.f, inv_dsy = 1.f;
    float dsx = 1.f, dsy = 1.f;
    float amp = 8.f;                   // full-res px
    float k = 0.1f;                    // radians per full-res px
    float phase = 0.f;
    float r_in = 0.f, soft_in = 0.f;   // full-res px
    float r_out = 400.f, soft_out = 100.f;
};
inline float PuddleSmooth(float e0, float e1, float x) {
    if (e1 <= e0) return x < e0 ? 0.f : 1.f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}
inline void MapPuddle(const PuddleWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float dx = (lx - a.cx) * a.inv_dsx, dy = (ly - a.cy) * a.inv_dsy;  // full-res
    const float r = std::sqrt(dx * dx + dy * dy);
    const float w = PuddleSmooth(a.r_in, a.r_in + a.soft_in, r) *
                    (1.f - PuddleSmooth(a.r_out - a.soft_out, a.r_out, r));
    float ox = 0.f, oy = 0.f;
    if (r > 1e-4f && w > 0.f) {
        const float d = a.amp * std::sin(r * a.k - a.phase) * w / r;
        ox = dx * d * a.dsx;
        oy = dy * d * a.dsy;
    }
    *sx = lx + ox;
    *sy = ly + oy;
}

// ---------------------------------------------------------------- fisheye
// Radial power law inside radius R: rn' = rn^e (e > 1 magnifies the center,
// e < 1 pinches it); identity at and beyond R (continuous at rn = 1).
struct FisheyeWarpArgs {
    WarpCommon c;
    float cx = 0.f, cy = 0.f;
    float inv_radius = 0.01f;          // 1 / R (render px)
    float expo = 1.f;
};
inline void MapFisheye(const FisheyeWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float dx = lx - a.cx, dy = ly - a.cy;
    const float rn = std::sqrt(dx * dx + dy * dy) * a.inv_radius;
    float s = 1.f;
    if (rn > 1e-6f && rn < 1.f) s = std::pow(rn, a.expo - 1.f);  // rn^e / rn
    *sx = a.cx + dx * s;
    *sy = a.cy + dy * s;
}

// ---------------------------------------------------------------- magnify
// Elliptical lens: inside, the source is scaled toward the center by 1/mag;
// the rim eases back to identity over `soft` (fraction of the radius).
struct MagnifyWarpArgs {
    WarpCommon c;
    float cx = 0.f, cy = 0.f;
    float inv_rx = 0.01f, inv_ry = 0.01f;  // 1 / radii (render px)
    float inv_mag = 0.5f;
    float soft = 0.2f;                     // 0..1
};
inline void MapMagnify(const MagnifyWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float dx = lx - a.cx, dy = ly - a.cy;
    const float ex = dx * a.inv_rx, ey = dy * a.inv_ry;
    const float e = std::sqrt(ex * ex + ey * ey);
    const float t = 1.f - PuddleSmooth(1.f - a.soft, 1.f, e);
    const float s = 1.f + (a.inv_mag - 1.f) * t;
    *sx = a.cx + dx * s;
    *sy = a.cy + dy * s;
}

// ---------------------------------------------------------------- polar
// mode 1 Rect -> Polar: the source rectangle is wrapped into a ring (source
// top at the outer radius; x runs clockwise from 12 o'clock, `repeats` times).
// mode 2 Polar -> Rect: the inverse unwrap of a ring into the rectangle.
struct PolarWarpArgs {
    WarpCommon c;
    int mode = 1;
    float cx = 0.f, cy = 0.f;
    float r_in = 0.f, r_out = 100.f;  // render px
    float angle = 0.f;                // radians
    float repeats = 1.f;
    float fw = 100.f, fh = 100.f;     // frame (layer) size, render px
};
constexpr float kWarpTwoPi = 6.28318530717958647692f;
inline void MapPolar(const PolarWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    if (a.mode == 2) {
        const float th = lx / a.fw * kWarpTwoPi / a.repeats - a.angle;
        const float v = 1.f - ly / a.fh;
        const float r = a.r_in + v * (a.r_out - a.r_in);
        *sx = a.cx + r * std::sin(th);
        *sy = a.cy - r * std::cos(th);
        return;
    }
    const float dx = lx - a.cx, dy = ly - a.cy;
    const float r = std::sqrt(dx * dx + dy * dy);
    const float th = std::atan2(dx, -dy);  // 0 = up, clockwise positive
    float u = (th + a.angle) / kWarpTwoPi * a.repeats;
    u = u - std::floor(u);
    const float v = (r - a.r_in) / (a.r_out - a.r_in);
    *sx = u * a.fw;
    *sy = (1.f - v) * a.fh;
}


// ---------------------------------------------------------------- homography
// Corner Pin and Perspective: output -> source through a host-inverted 3x3
// (row-major h[0..8]). Points behind the projection (w <= 0) return the
// kWarpOutside sentinel (transparent under every edge policy).
struct HomographyWarpArgs {
    WarpCommon c;
    float h[9] = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f};
};
inline void MapHomography(const HomographyWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float w = a.h[6] * lx + a.h[7] * ly + a.h[8];
    if (w <= 1e-6f) {  // behind the camera: transparent under every edge policy
        *sx = kWarpOutside;
        *sy = kWarpOutside;
        return;
    }
    *sx = (a.h[0] * lx + a.h[1] * ly + a.h[2]) / w;
    *sy = (a.h[3] * lx + a.h[4] * ly + a.h[5]) / w;
}
// Host helpers (double precision): unit square -> quad, and 3x3 inverse.
bool SquareToQuad(const double q[8], double m[9]);
bool Invert3x3(const double m[9], double inv[9]);
// Output layer px -> plane px for a card of size fw x fh rotated by
// R = Rz(roll) Ry(swing) Rx(tilt) (radians) at camera distance D (px), scaled
// by `scale`, its center projected to (cx, cy). Returns the inverse
// homography with w > 0 in front of the camera (the Perspective warp's math,
// shared with textures on a plane).
bool PerspectivePlaneInverse(double fw, double fh, double cx, double cy, double tilt,
                             double swing, double roll, double D, double scale, double inv[9]);

// ---------------------------------------------------------------- bubble
// Smooth FBM displacement (one or two sets), drifting with Shift Speed.
// Noise is evaluated in FULL-RES px at (p - shift); displacement is
// 2*(n - 0.5)*amp full-res px per axis (independent salts per axis).
struct BubbleWarpArgs {
    WarpCommon c;
    int count = 1;
    float cell[2] = {120.f, 60.f};       // full-res px
    float amp[2] = {20.f, 10.f};         // full-res px
    float shx[2] = {0.f, 0.f}, shy[2] = {0.f, 0.f};  // full-res px (speed * time)
    int octaves[2] = {3, 3};
    uint32_t salt[2] = {0u, 0u};
    float inv_dsx = 1.f, inv_dsy = 1.f, dsx = 1.f, dsy = 1.f;
};
void MapBubble(const BubbleWarpArgs& a, float lx, float ly, float* sx, float* sy);

// ---------------------------------------------------------------- edge stretch
// Keep the center (squeezed by `squeeze`), stretch the edges out to the frame:
// piecewise-linear, monotonic, symmetric about the frame center on one axis.
struct EdgeStretchArgs {
    WarpCommon c;
    int vertical = 0;
    float extent = 100.f;       // frame size on the stretched axis (render px)
    float half_out = 0.3f;      // output half-center, fraction of the frame
    float half_src = 0.4f;      // source half-center (half_out / squeeze, <= 0.5)
};
inline void MapEdgeStretch(const EdgeStretchArgs& a, float lx, float ly, float* sx, float* sy) {
    const float v = a.vertical ? ly : lx;
    const float u = v / a.extent - 0.5f;
    const float au = u < 0.f ? -u : u;
    float f;
    if (au <= a.half_out) {
        f = au * (a.half_src / a.half_out);
    } else {
        f = a.half_src + (au - a.half_out) * ((0.5f - a.half_src) / (0.5f - a.half_out));
    }
    const float out = (0.5f + (u < 0.f ? -f : f)) * a.extent;
    *sx = a.vertical ? lx : out;
    *sy = a.vertical ? out : ly;
}

// ---------------------------------------------------------------- tile scramble
// Frame-anchored tiles (full-res); each tile shows the image shifted by its
// own random offset (up to `amount` full-res px per axis) and optionally
// mirrored — a wall of small, randomly tilted mirrors.
struct TileScrambleArgs {
    WarpCommon c;
    float tw = 64.f, th = 64.f;         // full-res px
    float amount = 24.f;                // full-res px
    int flip = 0;                       // random per-tile mirroring
    uint32_t salt = 0;
    float inv_dsx = 1.f, inv_dsy = 1.f, dsx = 1.f, dsy = 1.f;
};
void MapTileScramble(const TileScrambleArgs& a, float lx, float ly, float* sx, float* sy);

// ---------------------------------------------------------------- chroma warp
// N spectral bands, band t = (i+0.5)/N sampled through the transform
// interpolated From -> To (scale + rotation about the center), weighted by
// hat-function RGB responses (red at t=0, green 0.5, blue 1) normalized per
// channel so a neutral image stays neutral. Premultiplied accumulation.
struct ChromaWarpArgs {
    WarpCommon c;
    int bands = 6;
    float cx = 0.f, cy = 0.f;
    float s0 = 1.f, s1 = 1.1f;          // scale From / To
    float r0 = 0.f, r1 = 0.f;           // rotation From / To (radians)
    float norm_r = 1.f, norm_g = 1.f, norm_b = 1.f;  // 1 / per-channel weight sums
};
inline void ChromaBandWeights(float t, float* wr, float* wg, float* wb) {
    const float r = 1.f - 2.f * t;
    const float g = 1.f - 2.f * (t < 0.5f ? 0.5f - t : t - 0.5f);
    const float b = 2.f * t - 1.f;
    *wr = r > 0.f ? r : 0.f;
    *wg = g > 0.f ? g : 0.f;
    *wb = b > 0.f ? b : 0.f;
}
void ChromaWarpNorms(int bands, float* nr, float* ng, float* nb);  // host

// ---------------------------------------------------------------- puff
// Displace along the source's own (premultiplied) luma gradient: central
// differences at +-dist render px on the bilinear source (Hold edges);
// displacement = amount * 0.5 * clamp(dLx, dLy, -1, 1) render px (so HDR luma
// can't exceed the pad). Brighter areas swell.
struct PuffWarpArgs {
    WarpCommon c;
    float amount_x = 30.f, amount_y = 30.f;  // render px
    float dist = 4.f;                        // render px
};

// ---------------------------------------------------------------- drops
// Concentric waves from up to 6 centers (render px): each adds a radial
// displacement amp_i sin(r k - phase_i) exp(-r decay) (r, amp in FULL-RES px).
struct DropsWarpArgs {
    WarpCommon c;
    int count = 1;
    float cx[6] = {0.f}, cy[6] = {0.f};
    float amp[6] = {0.f}, phase[6] = {0.f};
    float k = 0.1f, decay = 0.f;
    float inv_dsx = 1.f, inv_dsy = 1.f, dsx = 1.f, dsy = 1.f;
};
inline void MapDrops(const DropsWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    float ox = 0.f, oy = 0.f;
    const int n = a.count < 0 ? 0 : (a.count > 6 ? 6 : a.count);
    for (int i = 0; i < n; ++i) {
        const float dx = (lx - a.cx[i]) * a.inv_dsx, dy = (ly - a.cy[i]) * a.inv_dsy;
        const float r = std::sqrt(dx * dx + dy * dy);
        if (r > 1e-4f) {
            const float d = a.amp[i] * std::sin(r * a.k - a.phase[i]) * std::exp(-r * a.decay) / r;
            ox += dx * d * a.dsx;
            oy += dy * d * a.dsy;
        }
    }
    *sx = lx + ox;
    *sy = ly + oy;
}

// ---------------------------------------------------------------- mirror
// Warped mirror: the side t > 0 of the axis through (px, py) along (cs, sn)
// (side = +-1 picks it) shows the other side reflected, its distance scaled
// by `stretch`, rippled along the axis by amp (1 + growth t) sin(t k - phase)
// (t, amp in FULL-RES px; ds = mean downsample).
struct MirrorWarpArgs {
    WarpCommon c;
    float px = 0.f, py = 0.f, cs = 1.f, sn = 0.f, side = 1.f;
    float stretch = 1.f, amp = 0.f, k = 0.1f, phase = 0.f, growth = 0.f;
    float inv_ds = 1.f, ds = 1.f;
};
inline void MapMirror(const MirrorWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float dx = lx - a.px, dy = ly - a.py;
    const float s = dx * a.cs + dy * a.sn;
    const float t = (-dx * a.sn + dy * a.cs) * a.side;
    if (t <= 0.f) {
        *sx = lx;
        *sy = ly;
        return;
    }
    const float tf = t * a.inv_ds;
    const float w = a.amp * (1.f + a.growth * tf) * std::sin(tf * a.k - a.phase);
    const float ss = s + w * a.ds;
    const float ts = -t * a.stretch * a.side;
    *sx = a.px + ss * a.cs - ts * a.sn;
    *sy = a.py + ss * a.sn + ts * a.cs;
}


#define MRD_WARP_DECL(FN, ARGS) \
    template <class P>          \
    void FN(const ConstView<P>& src, const View<P>& dst, const ARGS& args);
MRD_WARP_DECL(TransformWarpRender, TransformWarpArgs)
MRD_WARP_DECL(VortexWarpRender, VortexWarpArgs)
MRD_WARP_DECL(WavesWarpRender, WavesWarpArgs)
MRD_WARP_DECL(PuddleWarpRender, PuddleWarpArgs)
MRD_WARP_DECL(FisheyeWarpRender, FisheyeWarpArgs)
MRD_WARP_DECL(MagnifyWarpRender, MagnifyWarpArgs)
MRD_WARP_DECL(PolarWarpRender, PolarWarpArgs)
MRD_WARP_DECL(HomographyWarpRender, HomographyWarpArgs)
MRD_WARP_DECL(BubbleWarpRender, BubbleWarpArgs)
MRD_WARP_DECL(EdgeStretchRender, EdgeStretchArgs)
MRD_WARP_DECL(TileScrambleRender, TileScrambleArgs)
MRD_WARP_DECL(ChromaWarpRender, ChromaWarpArgs)
MRD_WARP_DECL(PuffWarpRender, PuffWarpArgs)
MRD_WARP_DECL(DropsWarpRender, DropsWarpArgs)
MRD_WARP_DECL(MirrorWarpRender, MirrorWarpArgs)
#undef MRD_WARP_DECL

}  // namespace mrd
