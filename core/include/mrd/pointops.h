// mrd_core: per-pixel operations (point archetype). First resident: threshold.
#pragma once
#include "mrd/image.h"

namespace mrd {

// Rec.709 luma weights — duplicated in the GPU kernels with a sync comment;
// parity tests catch drift.
inline constexpr float kLumaR = 0.2126f;
inline constexpr float kLumaG = 0.7152f;
inline constexpr float kLumaB = 0.0722f;

inline float Luma709(const F4& c) { return c.r * kLumaR + c.g * kLumaG + c.b * kLumaB; }

struct ThresholdArgs {
    float level = 0.5f;     // luma pivot
    float softness = 0.f;   // half-width of the smoothstep ramp (0 = hard step)
    bool invert = false;
    int origin_x = 0;       // dst(0,0) corresponds to src(origin_x, origin_y)
    int origin_y = 0;
};

// Luma threshold to black/white RGB; alpha passes through untouched. HDR-safe:
// out-of-range luma clamps into the step naturally, no NaN paths.
template <class P>
void ThresholdRender(const ConstView<P>& src, const View<P>& dst, const ThresholdArgs& args);

}  // namespace mrd
