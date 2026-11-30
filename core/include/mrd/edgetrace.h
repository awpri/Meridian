// mrd_core: edge trace (T0-11) — 3x3 Sobel on Rec.709 luma.
//   gx/gy = Sobel taps (clamped sampling at frame borders)
//   mag   = sqrt(gx^2 + gy^2) * 0.25 * strength    (0.25 normalizes a unit
//           step edge to ~1.0 at strength 1)
// Modes: WhiteOnBlack (rgb = mag), BlackOnWhite (rgb = 1 - mag, clamped),
// OverSource (rgb = src + mag, additive highlight). Alpha passes through.
#pragma once
#include "mrd/image.h"

namespace mrd {

enum class EdgeTraceMode : int { WhiteOnBlack = 1, BlackOnWhite = 2, OverSource = 3 };

struct EdgeTraceArgs {
    float strength = 1.f;   // UI percent / 100
    EdgeTraceMode mode = EdgeTraceMode::WhiteOnBlack;
    int origin_x = 0, origin_y = 0;  // dst(0,0) in src-buffer coords
};

template <class P>
void EdgeTraceRender(const ConstView<P>& src, const View<P>& dst, const EdgeTraceArgs& args);

}  // namespace mrd
