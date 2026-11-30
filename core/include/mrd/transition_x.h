// mrd_core: content- and motion-driven transitions (Tier 8, batch 7).
// Same contract as the wipe engine (mrd/transition.h): progress 0 is pure A,
// progress 1 is pure B, bit-exact, for every parameter combination; both
// inputs nullable and bounds-guarded; frame-anchored full-res patterns.
// GPU mirrors live in each effect's .kernel (sync comments there).
#pragma once
#include <cstdint>

#include "mrd/noise.h"
#include "mrd/transition.h"

namespace mrd {

// Rec.709 luma of PREMULTIPLIED color, clamped to [0,1] (transparent = dark).
inline float LumaPremult01(const F4& c) {
    const float l = (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) * c.a;
    return l < 0.f ? 0.f : (l > 1.f ? 1.f : l);
}

// T8-44 Luma Dissolve: the reveal order is the luminance of A, B, or their
// average; Bright First reverses the order (field -> 1 - field).
struct LumaDissolveArgs {
    WipeCommon c;       // c.invert = Bright First
    int source = 3;     // 1 = From (A), 2 = To (B), 3 = both (average)
};
template <class P>
void LumaDissolveRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                        const LumaDissolveArgs& args);

// T8-51 Static Dissolve: reveal order from frame-anchored noise — Pixel
// Static (hard cells of `size` full-res px) or Speckle (smooth value-noise
// blobs) — plus monochrome TV static mixed over the result, peaking at the
// midpoint (static_amount * ThroughEnvelope). `frame_salt` re-randomizes
// both every frame when animated (the host then keys the cache on time).
struct StaticDissolveArgs {
    WipeCommon c;
    int style = 1;                       // 1 pixel static, 2 speckle
    float size = 1.f;                    // cell, FULL-RES px
    uint32_t salt = 0;                   // pattern salt (seed [+ frame])
    uint32_t static_salt = 0;            // overlay salt (seed [+ frame])
    float static_amount = 0.5f;          // 0..1 peak overlay strength
    float inv_dsx = 1.f, inv_dsy = 1.f;
};
template <class P>
void StaticDissolveRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                          const StaticDissolveArgs& args);

// T8-32 Diffuse Dissolve: every pixel samples from a random offset (hash per
// full-res pixel, nearest-pixel — the scrambled look). A diffuses away as
// progress rises (amount * p), B diffuses into place (amount * (1-p)), and
// the two crossfade (premultiplied, exact endpoints).
struct DiffuseDissolveArgs {
    float progress = 0.f;
    float amount_x = 40.f, amount_y = 40.f;  // max offset, RENDER px per axis
    uint32_t salt = 0;
    float inv_dsx = 1.f, inv_dsy = 1.f;       // render -> full-res (hash grid)
    float layer_x0 = 0.f, layer_y0 = 0.f;
    int origin_ax = 0, origin_ay = 0, origin_bx = 0, origin_by = 0;
};
template <class P>
void DiffuseDissolveRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                           const DiffuseDissolveArgs& args);

// Deterministic per-pixel offset in [-1,1]^2 (shared by CPU/GPU paths).
inline void DiffuseOffset(float px_full, float py_full, uint32_t salt, float* ox, float* oy) {
    const uint32_t ix = (uint32_t)(int32_t)std::floor(px_full);
    const uint32_t iy = (uint32_t)(int32_t)std::floor(py_full);
    *ox = Hash01(ix, iy, salt) * 2.f - 1.f;
    *oy = Hash01(ix, iy, salt ^ 0x68E31DA4u) * 2.f - 1.f;
}

// T8-52 Tile Scatter: the frame breaks into a frame-anchored tile grid. A's
// tiles fly outward (random direction/speed per tile, up to `spread` tiles)
// and shrink as progress rises; B's tiles fly in from scattered positions
// and grow into place; the two crossfade (premultiplied, exact endpoints).
// Gather: each output pixel searches the tiles that can reach it.
struct TileScatterArgs {
    float progress = 0.f;
    float tile = 48.f;                    // FULL-RES px
    float spread = 1.5f;                  // max travel, in tiles (0..3)
    float shrink = 1.f;                   // 0..1 scale lost over the flight
    uint32_t salt = 0;
    float dsx = 1.f, dsy = 1.f;           // full-res -> render
    float layer_x0 = 0.f, layer_y0 = 0.f;
    int origin_ax = 0, origin_ay = 0, origin_bx = 0, origin_by = 0;
};
template <class P>
void TileScatterRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                       const TileScatterArgs& args);

// Tile search reach (in tiles) for a flight fraction t — shared with hosts
// sizing the pad and with the kernel (mirrored there).
inline int TileScatterReach(float spread, float t) {
    return (int)std::ceil(spread * t) + 1;
}

}  // namespace mrd
