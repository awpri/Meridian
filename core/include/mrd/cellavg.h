// mrd_core: averaged-cell mosaic (T0-07's deferred "block average" mode):
// MRD Mosaic's grid — cells of `cell` FULL-RES px anchored to the layer frame;
// a render pixel x belongs to cell floor(((layer_x0 + x + 0.5) inv_ds) / cell)
// — with each cell showing the premultiplied mean of all its render pixels
// (pixels off the source read transparent; the count is the cell's geometric
// pixel count, so ROI renders match and cells over the layer's edge fade).
// Hosts pad by a cell. GPU mirror: core/kernels/mrd_cellavg_device.h
// (MrdCellAvgCells: one thread per cell -> a cells world; MrdCellAvg: lookup).
#pragma once

#include <cmath>

#include "mrd/image.h"

namespace mrd {

struct CellAvgArgs {
    float cell = 16.f;                     // full-res px (>= 1)
    float inv_dsx = 1.f, inv_dsy = 1.f;    // render -> full-res
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;        // src coord of dst(0,0)
};

// Cell index of the render pixel at layer render coordinate l (integer px).
inline int CellAvgIndex(int l, float inv_ds, float cell) {
    return (int)std::floor(((float)l + 0.5f) * inv_ds / cell);
}

// The render-px range [*l0, *l1] that can hold cell k (a superset; members
// are those whose CellAvgIndex is k).
inline void CellAvgSpan(int k, float inv_ds, float cell, int* l0, int* l1) {
    *l0 = (int)std::floor((float)k * cell / inv_ds) - 2;
    *l1 = (int)std::ceil((float)(k + 1) * cell / inv_ds) + 1;
}

template <class P>
void CellAvgRender(const ConstView<P>& src, const View<P>& dst, const CellAvgArgs& args);

}  // namespace mrd
