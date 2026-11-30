// mrd_core: spatial infill (Tier-6 T6-24, spatial half) — a push-pull pyramid
// fill of holes from their surroundings.
//
// Level 0 is the whole layer (layer-anchored; hosts pad globally): a keep
// weight w per pixel — 1 - hole, the hole from a matte layer (luma or alpha,
// optionally inverted, smoothstep over threshold +- softness, grown by
// `expand` px), or (fill_alpha) the layer's own alpha — and C0 = the
// premultiplied color x (fill_alpha ? 1 : w), W0 = w.
// Push: each level halves (ceil) by averaging the existing children of C and
// W. Pull: at the top F = C / W (0 where W is 0); below,
//     F_L = C_L + (1 - W_L) x bilinear(F_{L+1})       (premultiplied)
// so kept pixels come back exactly and holes take a smooth fill weighted
// toward what surrounds them (fill_alpha: transparent areas become opaque).
// GPU mirror: core/kernels/mrd_infill_device.h (MrdInfillInit, MrdInfillDown
// per level, MrdInfillTop, MrdInfillUp per level, the last writing dst).
#pragma once

#include "mrd/image.h"

namespace mrd {

inline constexpr int kInfillMaxLevels = 15;
inline constexpr int kInfillMaxExpand = 8;

struct InfillArgs {
    int fill_alpha = 0;           // 1: holes = the layer's transparency (no matte)
    int use_alpha = 0;            // matte channel: 0 luma, 1 alpha
    int invert = 0;
    float thr = 0.5f, soft = 0.1f;
    int expand = 0;               // grow holes (render px, max filter)
    int show = 1;                 // 1 result, 2 the hole matte (1 - w) as gray
    int lw = 1, lh = 1;           // layer size (render px) = level 0
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;        // src coord of dst(0,0)
    int origin2_x = 0, origin2_y = 0;      // matte coord of dst(0,0)
};

// Level sizes (level 0 = the layer, each next one ceil-halved) down to 1 x 1
// or the cap; always at least two levels.
inline int InfillLevels(int w, int h, int* lw, int* lh) {
    lw[0] = w;
    lh[0] = h;
    int n = 1;
    while (n < kInfillMaxLevels) {
        if (w <= 1 && h <= 1 && n >= 2) break;
        w = (w + 1) / 2;
        h = (h + 1) / 2;
        lw[n] = w;
        lh[n] = h;
        ++n;
    }
    return n;
}

// Keep weight at layer pixel (lx, ly); the source's (0,0) at layer (sx0, sy0),
// the matte's at (mx0, my0). matte may be empty (w == 0): nothing is a hole
// unless fill_alpha.
template <class P>
float InfillWeight(const ConstView<P>& src, const ConstView<P>& matte, const InfillArgs& a, int sx0, int sy0,
                   int mx0, int my0, int lx, int ly);

template <class P>
void InfillRender(const ConstView<P>& src, const ConstView<P>& matte, const View<P>& dst, const InfillArgs& args);

}  // namespace mrd
