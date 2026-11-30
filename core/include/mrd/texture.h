// mrd_core: the procedural texture engine (Tier 4 textures/clouds, T4-28..50).
//
// One per-pixel function: a `kind` evaluates a texture at the pixel's
// FULL-RES layer position (frame-anchored, preview-stable; shifted by Shift
// Speed * time), producing RGB (scalar kinds replicate one value); a shared
// colorize stage (grayscale / two-color ramp / psychedelic cosine palette /
// native color) and a shared composite stage (the linear gradient's five blend
// modes + opacity + fill) finish it. Noise is the bit-identical hash noise of
// mrd/noise.h plus an EVOLUTION dimension: two 2D slices lerped by
// smoothstep(fract(z)), so textures morph in time like a 3D noise.
// GPU mirror: core/kernels/mrd_texture_device.h (statement-for-statement).
#pragma once
#include <cmath>
#include <cstdint>

#include "mrd/image.h"
#include "mrd/noise.h"

namespace mrd {

enum TextureKind : int {
    kTexClouds = 1,        // k0 contrast, k1 brightness
    kTexColorSmooth = 2,   // per-channel FBM; k0 contrast
    kTexMultColor = 3,     // FBM x color FBM; k0 contrast, k2 color scale, k3 color strength
    kTexPsyko = 4,         // domain-warped FBM (k2 warp) — made for the psychedelic palette
    kTexVortex = 5,        // k0,k1 center (full-res), k2 1/radius, k3 twist (rad), k4 contrast
    kTexPerspective = 6,   // k0..k8 homography render px -> plane full-res px; k9 horizon fade; k10 contrast
    kTexRidges = 7,        // ridged multifractal; k0 contrast, k2 swirl warp
    kTexFlux = 8,          // domain-warped FBM; k0 contrast, k2 warp
    kTexFolded = 9,        // folded noise; k2 warp, k3 folds
    kTexNeurons = 10,      // ridge lines; k2 warp, k3 sharpness exponent
    kTexMicro = 11,        // shaded bumpy surface; k0,k1 light dir, k2 bump strength
    kTexNoiseEmboss = 12,  // lit + specular relief; k0..2 light vec, k2.. see below
    kTexSpots = 13,        // warped Worley discs; k2 warp, k3 radius, k4 softness
    kTexCells = 14,        // rotating Worley; k0 cos, k1 sin, k2 jitter, k3 mode (1 F1, 2 edges, 3 F2)
    kTexPlasma = 15,       // sum of sines; k0,k1 center (full-res)
    kTexMoire = 16,        // two ring sets; k0,k1 / k2,k3 centers, k4 freq ratio, k5 phase 2
    kTexChromaSpiral = 17, // per-channel spiral-sampled FBM; k0,k1 center, k2 spiral, k3 scale step, k4 contrast
    kTexLoops = 18,        // three ring sets (R,G,B); k2..k4 relative sizes, k5 radius, k6 thickness
    kTexTiles = 19,        // k2 shape (1 hex,2 tri,3 diamond,4 star), k3 morph, k4 grout, k5 variation
    kTexWeave = 20,        // over-under strands; k3 noise scale, k4/k5 strand phase offsets
    kTexNoisePaint = 21,   // flow-aligned streaks; k2 stroke step, k3 bristle size, k4 contrast
    kTexPsykoBlobs = 22,   // source luma + Worley blobs; k2 source mix, k3 radius, k4 soft, k5 blob mix
    kTexPsykoStripes = 23, // source luma + stripes; k0,k1 direction, k2 source mix, k3 stripe mix
    kTexGrid = 24,         // lines on a perspective plane; k0..k8 homography, k9 fade, k10 width
    kTexShape = 25         // star/flower SDF; k0,k1 center, k2 radius, k3 points, k4 pointiness,
                           // k5 roundness, k6 swirl, k7 rotation, k8 softness, k9 outline
};

struct TextureArgs {
    int kind = kTexClouds;
    float cell = 200.f;                 // base feature size, FULL-RES px
    int octaves = 4;
    float shx = 0.f, shy = 0.f;         // shift (full-res px, speed * time)
    float evo = 0.f;                    // evolution coordinate
    uint32_t salt = 0;
    float k[12] = {0};                  // kind parameters
    // colorize
    int color_mode = 1;                 // 1 native/gray, 2 grayscale, 3 ramp, 4 psychedelic
    float c0[3] = {0.f, 0.f, 0.f}, c1[3] = {1.f, 1.f, 1.f};
    float psy_cycles = 1.f, psy_phase = 0.f;
    // composite (same codes as the linear gradient)
    int blend = 1;                      // 1 normal, 2 multiply, 3 screen, 4 add, 5 overlay
    float opacity = 1.f;
    int fill = 1;                       // normal blend fills transparent areas
    // placement
    float layer_x0 = 0.f, layer_y0 = 0.f, inv_dsx = 1.f, inv_dsy = 1.f;
    int origin_x = 0, origin_y = 0;
};

// Evolving value noise / FBM (salted slices lerped along z).
inline float EvoNoise01(float fx, float fy, float cell, uint32_t salt, float z) {
    const float zf = std::floor(z);
    const float t0 = z - zf;
    const float t = t0 * t0 * (3.f - 2.f * t0);
    const uint32_t zi = (uint32_t)(int32_t)zf;
    const float a = ValueNoise01(fx, fy, cell, salt + zi * 0x632BE5ABu);
    const float b = ValueNoise01(fx, fy, cell, salt + (zi + 1u) * 0x632BE5ABu);
    return a + (b - a) * t;
}
inline float EvoFbm01(float fx, float fy, float cell, uint32_t salt, int octaves, float z) {
    float sum = 0.f, amp = 1.f, norm = 0.f, c = cell;
    for (int i = 0; i < octaves; ++i) {
        sum += EvoNoise01(fx, fy, c, salt + (uint32_t)i * 0x9E3779B9u, z * (1.f + 0.5f * (float)i)) * amp;
        norm += amp;
        amp *= 0.5f;
        c *= 0.5f;
    }
    return sum / norm;
}

// Evaluates the texture at layer point (lx, ly) (render px): RGB + coverage
// in .a (1 for full-frame textures; shapes/grid lines use less). src_luma =
// the source pixel's Rec.709 luma (kinds that mix the layer in use it).
F4 TextureEval(const TextureArgs& a, float lx, float ly, float src_luma);
// Colorize + composite over the source pixel.
F4 TexturePixel(const TextureArgs& a, const F4& src, float lx, float ly);

template <class P>
void TextureRender(const ConstView<P>& src, const View<P>& dst, const TextureArgs& args);

}  // namespace mrd
