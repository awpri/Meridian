// mrd_core: averaged-cell mosaic (see mrd/cellavg.h). Device mirror:
// core/kernels/mrd_cellavg_device.h — same statements, same order.
#include "mrd/cellavg.h"

#include <vector>

namespace mrd {

template <class P>
void CellAvgRender(const ConstView<P>& src, const View<P>& dst, const CellAvgArgs& a) {
    const float cell = a.cell > 1.f ? a.cell : 1.f;
    const int lx0 = (int)a.layer_x0, ly0 = (int)a.layer_y0;
    const int sx0 = lx0 - a.origin_x, sy0 = ly0 - a.origin_y;  // layer coords of src(0,0)
    const int kx0 = CellAvgIndex(lx0, a.inv_dsx, cell), kx1 = CellAvgIndex(lx0 + dst.w - 1, a.inv_dsx, cell);
    const int ky0 = CellAvgIndex(ly0, a.inv_dsy, cell), ky1 = CellAvgIndex(ly0 + dst.h - 1, a.inv_dsy, cell);
    const int cw = kx1 - kx0 + 1, ch = ky1 - ky0 + 1;
    std::vector<F4> cells((size_t)cw * ch);
    // MrdCellAvgCells.
    for (int j = 0; j < ch; ++j)
        for (int i = 0; i < cw; ++i) {
            const int kx = kx0 + i, ky = ky0 + j;
            int x0, x1, y0, y1;
            CellAvgSpan(kx, a.inv_dsx, cell, &x0, &x1);
            CellAvgSpan(ky, a.inv_dsy, cell, &y0, &y1);
            float r = 0.f, g = 0.f, b = 0.f, al = 0.f, n = 0.f;
            for (int ly = y0; ly <= y1; ++ly) {
                if (CellAvgIndex(ly, a.inv_dsy, cell) != ky) continue;
                for (int lx = x0; lx <= x1; ++lx) {
                    if (CellAvgIndex(lx, a.inv_dsx, cell) != kx) continue;
                    n += 1.f;
                    const int sx = lx - sx0, sy = ly - sy0;
                    if (sx < 0 || sy < 0 || sx >= src.w || sy >= src.h) continue;
                    const F4 c = Traits<P>::load(src.at(sx, sy));
                    r += c.r * c.a;
                    g += c.g * c.a;
                    b += c.b * c.a;
                    al += c.a;
                }
            }
            const float inv = n > 0.f ? 1.f / n : 0.f;
            cells[(size_t)j * cw + i] = F4{r * inv, g * inv, b * inv, al * inv};
        }
    // MrdCellAvg.
    for (int y = 0; y < dst.h; ++y) {
        const int j = CellAvgIndex(ly0 + y, a.inv_dsy, cell) - ky0;
        for (int x = 0; x < dst.w; ++x) {
            const int i = CellAvgIndex(lx0 + x, a.inv_dsx, cell) - kx0;
            const F4& c = cells[(size_t)j * cw + i];
            const float inv = c.a > 1e-6f ? 1.f / c.a : 0.f;
            dst.at(x, y) = Traits<P>::store(F4{c.r * inv, c.g * inv, c.b * inv, c.a});
        }
    }
}

template void CellAvgRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const CellAvgArgs&);
template void CellAvgRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const CellAvgArgs&);
template void CellAvgRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const CellAvgArgs&);

}  // namespace mrd
