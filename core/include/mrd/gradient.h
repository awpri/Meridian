// mrd_core: radial gradient (T0-09) — generator archetype, frame-relative.
//   d = |p - center| * inv_radius          (render-space layer coords)
//   t = smoothstep(0,1,d) or clamp(d)      (Smooth / Linear falloff)
//   g.rgb = lerp(inner, outer, t), g.a = 1
//   out   = lerp(src, g, blend)            (blend 1 = pure gradient, opaque)
// All field parameters precomputed host-side; pixel positions are layer-space
// pixel centers, so ROI sub-rects and full frames agree exactly.
#pragma once
#include "mrd/image.h"

namespace mrd {

enum class GradientFalloff : int { Smooth = 1, Linear = 2 };  // values match the UI popup

struct RadialGradientArgs {
    float cx = 0.f, cy = 0.f;      // center, render-space layer coords
    float inv_radius = 1.f;        // 1 / radius px
    float inner[3] = {1.f, 1.f, 1.f};
    float outer[3] = {0.f, 0.f, 0.f};
    GradientFalloff falloff = GradientFalloff::Smooth;
    float blend = 1.f;             // 0..1 mix over the source (all four channels)
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;        // dst(0,0) in src-buffer coords
};

template <class P>
void GradientRadialRender(const ConstView<P>& src, const View<P>& dst,
                          const RadialGradientArgs& args);

}  // namespace mrd
