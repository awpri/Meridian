// mrd_core: depth compositing (Tier-5 T5-11 Z-comp). Layer A (the source)
// and layer B each carry a depth map (aux layers: premultiplied luma, 0 =
// near unless inverted; a missing map reads as the far plane 1). Per pixel
// the nearer layer goes in front:
//     w = front weight of A = step / smoothstep of (dB - (dA + offset))
//         over [-soft, soft] (soft 0: A wins ties)
//     out = w (A over B) + (1 - w) (B over A)     (premultiplied)
// show 2: the front matte w as gray; 3: the depth difference 0.5 + (dB - dA').
// Straight in / straight out. GPU mirror: core/kernels/mrd_zcomp_device.h
// (MrdZMask: the two depth maps -> w; MrdZComp: A, B, w -> dst).
#pragma once

#include "mrd/image.h"

namespace mrd {

struct ZCompArgs {
    int invert = 0;              // depth maps: 1 = white is near
    float offset = 0.f;          // added to A's depth (moves A back when > 0)
    float soft = 0.f;            // transition half-width (depth units)
    int show = 1;                // 1 result, 2 front matte, 3 depth difference
    int origin_x = 0, origin_y = 0;      // A coord of dst(0,0)
    int origin_b_x = 0, origin_b_y = 0;  // B coord of dst(0,0)
    int origin_da_x = 0, origin_da_y = 0, origin_db_x = 0, origin_db_y = 0;  // depth map coords
};

// Depth (0 near .. 1 far) of a straight depth-map pixel; `has` 0: far.
inline float ZCompDepth(const F4& p, int has, int invert) {
    if (has == 0) return 1.f;
    float d = (0.2126f * p.r + 0.7152f * p.g + 0.0722f * p.b) * p.a;
    d = d < 0.f ? 0.f : (d > 1.f ? 1.f : d);
    return invert != 0 ? 1.f - d : d;
}

// A's front weight from the two depths.
inline float ZCompFront(float da, float db, const ZCompArgs& a) {
    const float t = db - (da + a.offset);
    if (a.soft <= 0.f) return t >= 0.f ? 1.f : 0.f;
    float u = (t + a.soft) / (2.f * a.soft);
    u = u < 0.f ? 0.f : (u > 1.f ? 1.f : u);
    return u * u * (3.f - 2.f * u);
}

// Any view may be empty (w == 0): an absent layer is transparent, an absent
// depth map is the far plane.
template <class P>
void ZCompRender(const ConstView<P>& A, const ConstView<P>& B, const ConstView<P>& DA, const ConstView<P>& DB,
                 const View<P>& dst, const ZCompArgs& args);

}  // namespace mrd
