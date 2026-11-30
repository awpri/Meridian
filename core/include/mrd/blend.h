// mrd_core: the two-layer blend engine (Tier-5 / Tier-9 compositing utilities).
//
// Per pixel, A = this layer, B = the layer param (transparent when absent) or
// a constant color. Optional per-input color adjustment first (darks/lights
// remap + saturation). Then either
//   kind 1 (composite): top over bottom with a blend mode, W3C compositing:
//     co = as (1 - ab) Cs + as ab B(Cb, Cs) + (1 - as) ab Cb,  ao = as + ab (1 - as)
//     (as = top alpha x opacity; `swap` picks which input is on top)
//   kind 2 (math): A's color only, lerped toward B(A, operand) by opacity
//     (x the operand layer's alpha); A's alpha kept.
// Blend modes are the W3C / PDF set (separable + the four HSL modes) plus
// Add, Subtract, Divide, Average. Straight in / straight out.
// GPU mirror: core/kernels/mrd_blend_device.h (MrdBlendPixel) — same order.
#pragma once
#include <cmath>

#include "mrd/image.h"

namespace mrd {

enum BlendMode : int {
    kBlNormal = 1, kBlAdd, kBlSubtract, kBlMultiply, kBlScreen, kBlOverlay, kBlSoftLight,
    kBlHardLight, kBlColorDodge, kBlColorBurn, kBlLinearBurn, kBlVividLight, kBlLinearLight,
    kBlPinLight, kBlHardMix, kBlDifference, kBlExclusion, kBlDarken, kBlLighten, kBlDarkerColor,
    kBlLighterColor, kBlDivide, kBlAverage, kBlHue, kBlSaturation, kBlColor, kBlLuminosity
};
inline constexpr int kBlendModeCount = 27;

struct BlendArgs {
    int mode = kBlNormal;
    int kind = 1;              // 1 composite, 2 math
    int swap = 0;              // composite: 1 = A (this layer) on top of B
    float opacity = 1.f;
    int use_const = 0;         // 1: B is the constant color k (opaque)
    float k[3] = {0.f, 0.f, 0.f};
    int adjust = 0;            // 1: apply the per-input adjustments below
    float darks[2][3] = {{0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}};   // [0] A, [1] B
    float lights[2][3] = {{1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}};
    float sat[2] = {1.f, 1.f};
    int origin_x = 0, origin_y = 0;    // A coord of dst(0,0)
    int origin2_x = 0, origin2_y = 0;  // B coord of dst(0,0)
};

// One blended pixel (straight in, straight out).
F4 BlendPixel(const F4& a, const F4& b, const BlendArgs& args);

// b may be empty (w == 0): B is transparent (or the constant when use_const).
template <class P>
void BlendRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst, const BlendArgs& args);

}  // namespace mrd
