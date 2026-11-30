// mrd_core: film grain (T0-04) — time-varying, frame-relative point op.
//   out.rgb = src.rgb + amount * n;  alpha untouched
// where n is zero-mean triangular value noise sampled at FULL-RES layer
// coordinates, so the pattern is stable across ROI renders and looks
// proportionally identical in downsampled previews. Monochrome shares one
// noise field across RGB; color mode salts each channel independently.
// The salt encodes user Seed and (when animated) the frame index — the aegl
// time_varying hook keys AE's cache accordingly.
#pragma once
#include <cstdint>

#include "mrd/image.h"

namespace mrd {

struct GrainArgs {
    float amount = 0.2f;      // amplitude (UI percent / 100)
    float size = 1.f;         // grain cell size in FULL-RES pixels
    uint32_t salt = 0;        // seed*9973 (+ frame when animated)
    bool mono = true;
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0), render space
    float inv_dsx = 1.f, inv_dsy = 1.f;    // render -> full-res coordinate scale
    int origin_x = 0, origin_y = 0;        // dst(0,0) in src-buffer coords
};

template <class P>
void GrainRender(const ConstView<P>& src, const View<P>& dst, const GrainArgs& args);

}  // namespace mrd
