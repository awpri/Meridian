// mrd_core: separable blur (Gaussian / triangle / box) — CPU reference path.
// The GPU kernel (effects/blur_gauss/kernels/blur_gauss.kernel) mirrors this
// math tap-for-tap; if you change weights or edge policy here, change it there
// and rely on the parity tests to catch drift.
#pragma once
#include "mrd/image.h"

namespace mrd {

enum class BlurFilter : int { Gauss = 1, Tri = 2, Box = 3 };   // values match the UI popup (1-based)

// Edge policies (values match the UI popup, 1-based):
//   Repeat      — all taps clamp (color AND alpha, like HoldFrame), then alpha is
//                 multiplied by a coverage window W = min(1, 2 * blur(inside)):
//                 W == 1 everywhere inside AND on the original border, and rolls
//                 off 1 -> 0 across the blur radius outside it. Net effect: the
//                 frame stays fully opaque up to its original border and the
//                 smear extends beyond it, fading gradually — the fade lives
//                 entirely OUTSIDE the frame (owner spec, 2026-07-08 retest: a
//                 border-centered fade reads like Transparent and is wrong).
//                 Requires output expansion (PF_OutFlag_I_EXPAND_BUFFER).
//   Transparent — out-of-bounds taps contribute nothing: edges fade with darkening
//                 (RGB and alpha both ramp down together, centered on the border).
//   HoldFrame   — out-of-bounds taps clamp fully and the output is clipped to the
//                 layer bounds: the frame edge stays hard (classic "repeat edge
//                 pixels"). Identical to Repeat inside the frame.
enum class EdgeMode : int { Repeat = 1, Transparent = 2, HoldFrame = 3 };

// Frozen weight semantics (v1):
//   sigma  = width * 0.5
//   gauss  w(k) = exp(-k^2 / (2*sigma^2)), truncated at |k| <= ceil(1.5*width)  (3 sigma)
//   tri    w(k) = max(0, 1 - |k| / (0.5*width + 1))
//   box    w(k) = clamp(0.5*width - |k| + 1, 0, 1)            (fractional edges animate smoothly)
// Taps are normalized by the sum of included weights, so edge truncation keeps
// overall gain at exactly 1. Radius is capped at kMaxRadius.
inline constexpr int kMaxRadius = 600;

int BlurSupportRadius(float width, BlurFilter f);
float BlurWeight(int k, float width, BlurFilter f);

struct BlurArgs {
    float width_x = 0.f;      // render-space width per axis (already downsample-scaled);
    float width_y = 0.f;      // <= 0 disables that axis
    BlurFilter filter = BlurFilter::Gauss;
    EdgeMode edge = EdgeMode::Repeat;
    int origin_x = 0;         // dst(0,0) corresponds to src(origin_x, origin_y)
    int origin_y = 0;
};

// Blurs all four channels independently (straight-alpha semantics; premultiply
// nuances are a documented QA check, not handled here in v1).
template <class P>
void BlurRender(const ConstView<P>& src, const View<P>& dst, const BlurArgs& args);

}  // namespace mrd
