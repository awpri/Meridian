// mrd_core: glow (T0-03) — first bounds-growing effect.
// Pipeline: extract highlights -> gaussian-blur them (Transparent edges, so
// the glow fades naturally) -> composite over/beyond the source.
//   H.rgb = max(src.rgb - threshold, 0) * src.a      (alpha-weighted: clear
//           areas don't glow)
//   H.a   = min(max(H.r, H.g, H.b), 1)               (glow's own coverage)
//   G     = blur(H)
//   composite (premultiplied internally, straight in/out):
//     gp = G.rgb * intensity, ga = min(G.a * intensity, 1)
//     Add:    outp = sp + gp                          (HDR-safe, default)
//     Screen: outp = c(sp) + c(gp) - c(sp)*c(gp)      (inputs clamped to 0..1)
//     out.a  = s.a + ga*(1 - s.a);  out.rgb = outp / max(out.a, 1e-6)
// Where the output extends beyond the layer, s = 0 and the glow stands alone.
// The GPU kernels mirror this math (sync comments there).
#pragma once
#include "mrd/image.h"

namespace mrd {

enum class GlowMode : int { Add = 1, Screen = 2 };  // values match the UI popup

struct GlowArgs {
    float threshold = 0.6f;
    float width_x = 40.f, width_y = 40.f;  // blur widths, downsample-scaled
    float intensity = 1.5f;                // gain (UI percent / 100)
    GlowMode mode = GlowMode::Add;
    int origin_x = 0, origin_y = 0;        // dst(0,0) in src coords (may be negative)
};

template <class P>
void GlowRender(const ConstView<P>& src, const View<P>& dst, const GlowArgs& args);

}  // namespace mrd
