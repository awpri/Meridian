// mrd_core: the look engine — the catalog's ColorFuse: up to three built-in
// looks applied in sequence, each mixed by its own amount, inside a "LUT
// space". The looks stand in for stylized 3D LUTs: each is one row of grade
// parameters (core/kernels/mrd_looks_table.h) run through one pipeline on
// display-referred values clamped to [0, 1] (a LUT's domain):
//   mono -> saturation about the luma -> split tone (soft light of a shadow ->
//   highlight tint chosen by luma) -> lift / gain per channel -> gamma ->
//   contrast S-curve x + c (smoothstep(x) - x) (monotone for c in [-2, 1]).
// The layer's pixels (Host space) are converted to the LUT space and back
// with mrd/colorspace.h (curve, gamut matrix, curve); equal spaces skip the
// conversion, and with no active look the pixel is untouched.
// Device mirror: core/kernels/mrd_looks_device.h — same statements.
#pragma once

#include "mrd/colorspace.h"
#include "mrd/image.h"

namespace mrd {

inline constexpr int kLookSlots = 3;

struct LookArgs {
    int host_tf = kTfSrgb, lut_tf = kTfSrgb;
    int convert = 0;                  // host space != LUT space
    float to_lut[9] = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f};   // host gamut -> LUT gamut
    float to_host[9] = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f};  // and back
    int look[kLookSlots] = {0, 0, 0};  // 0 none, 1..kLookCount (mrd_looks_table.h)
    float mix[kLookSlots] = {1.f, 1.f, 1.f};
    float amount = 1.f;
    int origin_x = 0, origin_y = 0;   // src coord of dst(0,0)
};

// Look `look` (1..MRD_LOOK_COUNT) on a display-referred color in [0, 1].
void LookApply(int look, float* r, float* g, float* b);

F4 LookPixel(const LookArgs& a, F4 c);

template <class P>
void LookRender(const ConstView<P>& src, const View<P>& dst, const LookArgs& a);

}  // namespace mrd
