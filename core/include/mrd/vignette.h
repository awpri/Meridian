// mrd_core: vignette (T0-05) — frame-relative point op.
// Superelliptical field fitted to the LAYER frame (not the rendered sub-rect):
//   u = |(px - cx) * inv_rx|,  v = |(py - cy) * inv_ry|   (corners land at d ~= 1)
//   d = ((u^p + v^p) / 2)^(1/p)          p = 2 is the classic ellipse
//   t = smoothstep(inner, outer, d)      inner = size*(1 - feather), outer = size
//   out.rgb = src.rgb * (1 - amount * t);  alpha untouched.
// Roundness (v1.1): 0 keeps the frame-fitted ellipse (p = 2, per-axis radii);
// positive blends both radii toward their mean — a perfect CIRCLE at +1;
// negative raises p toward 6 — boxier, frame-hugging contours. Corners stay
// anchored at d ~= 1 in every mode, so Size/Feather keep their meaning.
// All field parameters are precomputed host-side (MakeVignette) so CPU and GPU
// evaluate identical values. Pixel positions are layer-space pixel centers, so
// ROI sub-rects and full frames agree exactly.
#pragma once
#include "mrd/image.h"

namespace mrd {

struct VignetteArgs {
    float cx = 0.f, cy = 0.f;          // ellipse center (render-space layer coords)
    float inv_rx = 1.f, inv_ry = 1.f;  // 1 / half-extents (roundness-blended)
    float inner = 0.5f, outer = 1.f;   // falloff edges in d units
    float amount = 0.6f;               // darkening at/beyond outer (0..1)
    float exponent = 2.f;              // superellipse p (2 = ellipse; >2 = boxier)
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;        // dst(0,0) in src-buffer coords
};

// layer_w/h in render space (ref dims * downsample); size/feather/amount 0..1-ish;
// roundness in [-1, +1], 0 = frame-fitted ellipse (pre-v1.1 behavior).
VignetteArgs MakeVignette(float layer_w, float layer_h, float size, float feather,
                          float amount, float roundness);

template <class P>
void VignetteRender(const ConstView<P>& src, const View<P>& dst, const VignetteArgs& args);

}  // namespace mrd
