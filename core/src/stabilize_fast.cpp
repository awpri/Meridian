// mrd_core: the Stabilize analysis' heavy integer / byte loops (see mrd/stabilize.h), in a file of their own so the
// build can optimize just these (core/CMakeLists.txt: the project builds without an optimization level, and one
// analysis frame is a 1080p -> luma conversion plus a 1089-offset SAD table per measure; at -O0 the conversion alone
// is ~30 ms a frame). Nothing here is floating point except StabQ's luma, which the header defines for the whole
// engine (a tap's value is the same in either translation unit up to the compiler's rounding of that one expression;
// the signatures tolerate one code of it).
#include "mrd/stabilize.h"

#include <vector>

namespace mrd {

// The luma of a pixel, as the matcher reads it (core/src/stabilize.cpp's StabTapQ without the bounds test).
template <class P>
static inline int TapQ(const ConstView<P>& v, int ix, int iy) {
    if (v.w <= 0 || ix < 0 || iy < 0 || ix >= v.w || iy >= v.h) return 0;
    return StabQ(Traits<P>::load(v.at(ix, iy)));
}

// The S tables of a luma-plane pair for every offset at once: the integers StabSad sums per offset, with the
// loops turned inside out (grid point outermost, the offsets along a row innermost and contiguous) so the
// compiler can vectorize them. Valid when both planes are exactly the layer (the analysis' case), where
// StabGridPos' inset keeps every tap of every candidate inside the plane, and gives the same tables bit for bit
// (tested against the generic path). tabs: 4 quarter tables (turn) or the whole-grid table, each n x n.
void StabSadTablesQ(const ConstView<PxQ>& cur, const ConstView<PxQ>& f, const StabArgs& a, int r, bool turn,
                    std::vector<int>* tabs) {
    const int n = 2 * r + 1;
    tabs->assign((size_t)(turn ? 4 : 1) * (size_t)n * (size_t)n, 0);
    for (int j = 0; j < a.gy; ++j) {
        const int py = StabGridPos(j, a.gy, a.lh, r);
        for (int i = 0; i < a.gx; ++i) {
            const int px = StabGridPos(i, a.gx, a.lw, r);
            const int qc = cur.at(px, py).q;
            const int quarter = turn ? ((j >= a.gy / 2 ? 2 : 0) + (i >= a.gx / 2 ? 1 : 0)) : 0;
            int* t = tabs->data() + (size_t)quarter * (size_t)n * (size_t)n;
            for (int dy = 0; dy < n; ++dy) {
                const PxQ* row = &f.at(px - r, py + dy - r);
                int* tr = t + (size_t)dy * (size_t)n;
                for (int dx = 0; dx < n; ++dx) {
                    const int d = (int)row[dx].q - qc;
                    tr[dx] += d < 0 ? -d : d;
                }
            }
        }
    }
}

template <class P>
void StabQPlane(const ConstView<P>& v, int lw, int lh, int cx0, int cy0, uint8_t* out, std::ptrdiff_t rowbytes) {
    for (int y = 0; y < lh; ++y) {
        uint8_t* row = out + (std::ptrdiff_t)y * rowbytes;
        for (int x = 0; x < lw; ++x) row[x] = (uint8_t)TapQ(v, x - cx0, y - cy0);
    }
}

template void StabQPlane<Px8>(const ConstView<Px8>&, int, int, int, int, uint8_t*, std::ptrdiff_t);
template void StabQPlane<Px16>(const ConstView<Px16>&, int, int, int, int, uint8_t*, std::ptrdiff_t);
template void StabQPlane<PxF>(const ConstView<PxF>&, int, int, int, int, uint8_t*, std::ptrdiff_t);

}  // namespace mrd
