// mrd_core: drop shadow (T0-10) — bounds-growing.
// Pipeline: alpha matte -> gaussian blur (Transparent edges) sampled at an
// offset -> composite the black shadow UNDER the source:
//   sh   = blurredAlpha(p - offset) * opacity
//   out.a   = s.a + sh*(1 - s.a)          (source over shadow)
//   out.rgb = s.rgb*s.a / max(out.a, eps) (shadow is black: adds no color)
// Shadow Only outputs just the matte (black, alpha = sh).
// v1 limitation (BACKLOG note): the offset is rounded to whole render pixels;
// sub-pixel offsets need bilinear matte sampling and land in v1.1.
// The GPU kernels mirror this math (sync comments there).
#pragma once
#include "mrd/image.h"

namespace mrd {

struct DropShadowArgs {
    int offset_x = 7, offset_y = 7;      // integer render px (pre-rounded, ds-scaled)
    float softness_x = 10.f;             // blur widths, ds-scaled
    float softness_y = 10.f;
    float opacity = 0.5f;                // 0..1
    bool shadow_only = false;
    int origin_x = 0, origin_y = 0;      // dst(0,0) in src coords (may be negative)
};

template <class P>
void DropShadowRender(const ConstView<P>& src, const View<P>& dst, const DropShadowArgs& args);

}  // namespace mrd
