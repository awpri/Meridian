// mrd_core: depth conversion helpers for multi-stage CPU renderers.
//
// Rule for effects that chain core renderers (dissolve-through-X, glow
// composites, ...): intermediates live in 32f at EVERY project depth, so an
// 8/16 bpc render matches the 32f one up to the final store's rounding.
// Quantizing (and clamping) between stages compounds error — e.g. Through
// Glow's HDR halos clamped before the crossfade (rig finding, session 17).
#pragma once
#include <vector>

#include "mrd/image.h"

namespace mrd {

// Tightly packed 32f working copy of any-depth view.
template <class P>
std::vector<PxF> ToFloat(const ConstView<P>& v) {
    std::vector<PxF> out((size_t)v.w * v.h);
    for (int y = 0; y < v.h; ++y) {
        const P* row = v.row(y);
        PxF* o = &out[(size_t)y * v.w];
        for (int x = 0; x < v.w; ++x) o[x] = Traits<PxF>::store(Traits<P>::load(row[x]));
    }
    return out;
}

template <class P>
ConstView<PxF> FloatView(const std::vector<PxF>& px, const ConstView<P>& shape) {
    return ConstView<PxF>{px.data(), shape.w, shape.h, (std::ptrdiff_t)(shape.w * sizeof(PxF))};
}

// Final store of a 32f plane into the destination depth (clamps at 8/16).
template <class P>
void StoreFromFloat(const ConstView<PxF>& src, const View<P>& dst) {
    for (int y = 0; y < dst.h; ++y) {
        const PxF* s = src.row(y);
        P* d = dst.row(y);
        for (int x = 0; x < dst.w; ++x) d[x] = Traits<P>::store(Traits<PxF>::load(s[x]));
    }
}

// Owned 32f image with view accessors (scratch planes).
struct FloatPlane {
    std::vector<PxF> px;
    int w = 0, h = 0;
    FloatPlane(int w_, int h_) : px((size_t)w_ * h_), w(w_), h(h_) {}
    View<PxF> view() { return View<PxF>{px.data(), w, h, (std::ptrdiff_t)(w * sizeof(PxF))}; }
    ConstView<PxF> cview() const {
        return ConstView<PxF>{px.data(), w, h, (std::ptrdiff_t)(w * sizeof(PxF))};
    }
};

}  // namespace mrd
