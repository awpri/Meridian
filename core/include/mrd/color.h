// mrd_core: color adjustment ops (T0-06 Color Tune).
// Works in a Rec.709 YCbCr-style space:
//   Y  = 0.2126 R + 0.7152 G + 0.0722 B
//   Cb = (B - Y) / 1.8556          Cr = (R - Y) / 1.5748
//   R  = Y + 1.5748 Cr             B  = Y + 1.8556 Cb
//   G  = (Y - 0.2126 R - 0.0722 B) / 0.7152
// Order of operations: contrast (pivot 0.5) -> brightness (add) on Y;
// hue rotation and saturation scale on (Cb, Cr), folded into cos/sin terms.
// The GPU kernel mirrors these constants (sync comments there); cos/sin are
// computed ONCE host-side and passed in, so CPU and GPU use identical values.
// HDR-safe: no clamping in float; 8/16 clamp at store via traits.
#pragma once
#include "mrd/image.h"

namespace mrd {

struct ColorTuneArgs {
    float contrast = 1.f;     // gain around Y = 0.5
    float brightness = 0.f;   // added to Y (normalized units)
    float cos_sat = 1.f;      // cos(hue) * saturation
    float sin_sat = 0.f;      // sin(hue) * saturation
    int origin_x = 0;
    int origin_y = 0;
};

// Helper to fold UI params into the args (hue in degrees, sat/contrast 1 = neutral).
ColorTuneArgs MakeColorTune(float hue_deg, float saturation, float brightness, float contrast);

template <class P>
void ColorTuneRender(const ConstView<P>& src, const View<P>& dst, const ColorTuneArgs& args);

}  // namespace mrd
