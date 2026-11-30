#include "mrd/mosaic.h"

#include <algorithm>
#include <cmath>

namespace mrd {

template <class P>
void MosaicRender(const ConstView<P>& src, const View<P>& dst, const MosaicArgs& args) {
    const float cell = std::max(args.cell, 1.f);
    for (int y = 0; y < dst.h; ++y) {
        // Full-res layer coordinate of this row, then its cell's center row.
        const float fy = (args.layer_y0 + (float)y + 0.5f) * args.inv_dsy;
        const float cyf = (std::floor(fy / cell) + 0.5f) * cell;      // full-res
        const float ry = cyf / args.inv_dsy;                          // back to render
        for (int x = 0; x < dst.w; ++x) {
            const float fx = (args.layer_x0 + (float)x + 0.5f) * args.inv_dsx;
            const float cxf = (std::floor(fx / cell) + 0.5f) * cell;
            const float rx = cxf / args.inv_dsx;

            // Layer render coords -> src buffer coords, clamped to the checkout.
            int sx = (int)std::floor(rx - args.layer_x0) + args.origin_x;
            int sy = (int)std::floor(ry - args.layer_y0) + args.origin_y;
            sx = std::min(std::max(sx, 0), src.w - 1);
            sy = std::min(std::max(sy, 0), src.h - 1);
            dst.at(x, y) = src.at(sx, sy);  // whole pixel, alpha included
        }
    }
}

template void MosaicRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const MosaicArgs&);
template void MosaicRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const MosaicArgs&);
template void MosaicRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const MosaicArgs&);

}  // namespace mrd
