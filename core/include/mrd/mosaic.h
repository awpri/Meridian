// mrd_core: mosaic (T0-07) — frame-relative neighborhood op.
// Each output pixel shows the pixel at its cell's CENTER (crisp v1; an
// averaged-cell mode needs a per-cell reduction pass and is a backlog item).
// Cells are anchored to the LAYER frame in FULL-RES units, so the grid is
// stable across ROI renders and downsampled previews (same scheme as grain).
#pragma once
#include "mrd/image.h"

namespace mrd {

struct MosaicArgs {
    float cell = 16.f;        // cell size in FULL-RES pixels (>= 1)
    float inv_dsx = 1.f, inv_dsy = 1.f;    // render -> full-res coordinate scale
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0), render space
    int origin_x = 0, origin_y = 0;        // dst(0,0) in src-buffer coords
};

template <class P>
void MosaicRender(const ConstView<P>& src, const View<P>& dst, const MosaicArgs& args);

}  // namespace mrd
