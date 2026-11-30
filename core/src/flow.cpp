// mrd_core: block-matching motion field (see mrd/flow.h). Device mirror:
// core/kernels/mrd_flow_device.h — same statements, same order.
#include "mrd/flow.h"

#include <vector>

namespace mrd {

template <class P>
void FlowCoarse(const ConstView<P>& f, const FlowArgs& a, int k, int* C) {
    const int cw = FlowCoarseW(a), ch = FlowCoarseH(a);
    const int wx = (int)a.wx0[k], wy = (int)a.wy0[k];
    for (int cy = 0; cy < ch; ++cy)
        for (int cx = 0; cx < cw; ++cx) {
            int s = 0;
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i) s += FlowTap(f, cx * 4 + i - wx, cy * 4 + j - wy);
            C[cy * cw + cx] = (s + 8) >> 4;
        }
}

void FlowCoarseSearch(const int* C0, const int* C1, const FlowArgs& a, int bi, int bj, int* vx, int* vy) {
    const int cw = FlowCoarseW(a), ch = FlowCoarseH(a);
    const int b4 = a.block / 4;
    const int cr = a.cr < kFlowMaxCoarse ? a.cr : kFlowMaxCoarse;
    // The window is the block grown by half a block each side (overlapping its
    // neighbors): twice the context, so a repeating texture is less ambiguous.
    const int g = b4 / 2;
    int best = 0x7fffffff, bx = 0, by = 0;
    for (int dy = -cr; dy <= cr; ++dy)
        for (int dx = -cr; dx <= cr; ++dx) {
            int sad = 0;
            for (int j = -g; j < b4 + g; ++j)
                for (int i = -g; i < b4 + g; ++i) {
                    const int x = bi * b4 + i, y = bj * b4 + j;
                    const int q0 = (x >= 0 && y >= 0 && x < cw && y < ch) ? C0[y * cw + x] : 0;
                    const int x1 = x + dx, y1 = y + dy;
                    const int q1 = (x1 >= 0 && y1 >= 0 && x1 < cw && y1 < ch) ? C1[y1 * cw + x1] : 0;
                    sad += q0 > q1 ? q0 - q1 : q1 - q0;
                }
            const int cost = sad * 16 + dx * dx + dy * dy;
            if (cost < best) {
                best = cost;
                bx = dx;
                by = dy;
            }
        }
    *vx = bx;
    *vy = by;
}

template <class P>
void FlowRefine(const ConstView<P>& f0, const ConstView<P>& f1, const FlowArgs& a, int bi, int bj, int cvx, int cvy,
                int* vx, int* vy, int* valid) {
    const int B = a.block;
    const int w0x = (int)a.wx0[0], w0y = (int)a.wy0[0], w1x = (int)a.wx0[1], w1y = (int)a.wy0[1];
    const int lw = (int)std::ceil(a.lw), lh = (int)std::ceil(a.lh);
    // Is the block measurable? The structure tensor [[A, B], [B, C]] of Q's central differences over
    // the block's layer pixels (exact int64): both directions must be textured (the aperture problem:
    // a smooth gradient or a straight edge only fixes the motion across it, and its vector is a guess
    // that would outvote the textured blocks), i.e. trace >= 16 per pixel and
    // det / trace^2 >= 1 / 21 (the smaller eigenvalue >= ~5% of the trace).
    long long ta = 0, tb = 0, tc = 0;
    int cnt = 0;
    for (int j = 0; j < B; ++j)
        for (int i = 0; i < B; ++i) {
            const int px = bi * B + i, py = bj * B + j;
            if (px >= lw || py >= lh) continue;
            const int gx = FlowTap(f0, px + 1 - w0x, py - w0y) - FlowTap(f0, px - 1 - w0x, py - w0y);
            const int gy = FlowTap(f0, px - w0x, py + 1 - w0y) - FlowTap(f0, px - w0x, py - 1 - w0y);
            ta += gx * gx;
            tb += gx * gy;
            tc += gy * gy;
            ++cnt;
        }
    const long long tr = ta + tc, det = ta * tc - tb * tb;
    if (cnt == 0 || tr < 16LL * cnt || det * 21 < tr * tr) {
        *vx = 0;
        *vy = 0;
        *valid = 0;
        return;
    }
    int best = 0x7fffffff, bx = 0, by = 0;
    // Two centers: 4 x the coarse vector and 0 (the second only when they differ: a
    // static area must not be lost to a coarse mismatch); candidates seen twice cost the same.
    const int ncen = (cvx != 0 || cvy != 0) ? 2 : 1;
    for (int cen = 0; cen < ncen; ++cen)
        for (int ry = -3; ry <= 3; ++ry)
            for (int rx = -3; rx <= 3; ++rx) {
            const int tx = (cen == 0 ? cvx * 4 : 0) + rx, ty = (cen == 0 ? cvy * 4 : 0) + ry;
            int sad = 0;
            for (int j = 0; j < B; ++j)
                for (int i = 0; i < B; ++i) {
                    const int px = bi * B + i, py = bj * B + j;
                    if (px >= lw || py >= lh) continue;
                    const int q0 = FlowTap(f0, px - w0x, py - w0y);
                    const int q1 = FlowTap(f1, px + tx - w1x, py + ty - w1y);
                    sad += q0 > q1 ? q0 - q1 : q1 - q0;
                }
            const int cost = sad * 16 + tx * tx + ty * ty;
            if (cost < best) {
                best = cost;
                bx = tx;
                by = ty;
            }
            }
    *vx = bx;
    *vy = by;
    *valid = 1;
}

namespace {

// The upper median of n ints (n <= 9), by insertion sort.
inline int FlowMedian(int* v, int n) {
    for (int i = 1; i < n; ++i) {
        const int t = v[i];
        int j = i - 1;
        while (j >= 0 && v[j] > t) {
            v[j + 1] = v[j];
            --j;
        }
        v[j + 1] = t;
    }
    return v[n / 2];
}

}  // namespace

void FlowSmoothBlock(const int* vx, const int* vy, const int* valid, int nbx, int nby, int bi, int bj, int* sx,
                     int* sy) {
    // A measurable block takes the median of its 3 x 3 neighbors' valid vectors; an unmeasurable one
    // (flat, or only an edge) takes the median of the valid blocks within 3 blocks (7 x 7).
    const int R = valid[bj * nbx + bi] != 0 ? 1 : 3;
    int ax[49], ay[49], n = 0;
    for (int j = -R; j <= R; ++j)
        for (int i = -R; i <= R; ++i) {
            const int x = bi + i, y = bj + j;
            if (x < 0 || y < 0 || x >= nbx || y >= nby || valid[y * nbx + x] == 0) continue;
            ax[n] = vx[y * nbx + x];
            ay[n] = vy[y * nbx + x];
            ++n;
        }
    *sx = n > 0 ? FlowMedian(ax, n) : 0;
    *sy = n > 0 ? FlowMedian(ay, n) : 0;
}

void FlowField(const int* sx, const int* sy, int nbx, int nby, int block, float lx, float ly, float* vx, float* vy) {
    const float B = (float)block;
    const float u = (lx - 0.5f * B) / B, v = (ly - 0.5f * B) / B;
    const float fu = std::floor(u), fv = std::floor(v);
    const float tx = u - fu, ty = v - fv;
    int i0 = (int)fu, j0 = (int)fv;
    int i1 = i0 + 1, j1 = j0 + 1;
    i0 = i0 < 0 ? 0 : (i0 > nbx - 1 ? nbx - 1 : i0);
    i1 = i1 < 0 ? 0 : (i1 > nbx - 1 ? nbx - 1 : i1);
    j0 = j0 < 0 ? 0 : (j0 > nby - 1 ? nby - 1 : j0);
    j1 = j1 < 0 ? 0 : (j1 > nby - 1 ? nby - 1 : j1);
    const float a00 = (float)sx[j0 * nbx + i0], a10 = (float)sx[j0 * nbx + i1];
    const float a01 = (float)sx[j1 * nbx + i0], a11 = (float)sx[j1 * nbx + i1];
    const float b00 = (float)sy[j0 * nbx + i0], b10 = (float)sy[j0 * nbx + i1];
    const float b01 = (float)sy[j1 * nbx + i0], b11 = (float)sy[j1 * nbx + i1];
    *vx = (1.f - ty) * ((1.f - tx) * a00 + tx * a10) + ty * ((1.f - tx) * a01 + tx * a11);
    *vy = (1.f - ty) * ((1.f - tx) * b00 + tx * b10) + ty * ((1.f - tx) * b01 + tx * b11);
}

template <class P>
void FlowEstimate(const ConstView<P>& f0, const ConstView<P>& f1, const FlowArgs& a, const View<PxF>& out) {
    const int nbx = FlowBlocksX(a), nby = FlowBlocksY(a);
    const int cw = FlowCoarseW(a), ch = FlowCoarseH(a);
    std::vector<int> C0((size_t)cw * ch), C1((size_t)cw * ch);
    FlowCoarse(f0, a, 0, C0.data());
    FlowCoarse(f1, a, 1, C1.data());
    std::vector<int> vx((size_t)nbx * nby), vy((size_t)nbx * nby), ok((size_t)nbx * nby);
    for (int bj = 0; bj < nby; ++bj)
        for (int bi = 0; bi < nbx; ++bi) {
            int cx = 0, cy = 0;
            FlowCoarseSearch(C0.data(), C1.data(), a, bi, bj, &cx, &cy);
            const size_t k = (size_t)bj * nbx + bi;
            FlowRefine(f0, f1, a, bi, bj, cx, cy, &vx[k], &vy[k], &ok[k]);
        }
    std::vector<int> sx((size_t)nbx * nby), sy((size_t)nbx * nby);
    for (int bj = 0; bj < nby; ++bj)
        for (int bi = 0; bi < nbx; ++bi) {
            const size_t k = (size_t)bj * nbx + bi;
            FlowSmoothBlock(vx.data(), vy.data(), ok.data(), nbx, nby, bi, bj, &sx[k], &sy[k]);
        }
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            float fx, fy;
            FlowField(sx.data(), sy.data(), nbx, nby, a.block, a.layer_x0 + (float)x + 0.5f,
                      a.layer_y0 + (float)y + 0.5f, &fx, &fy);
            out.at(x, y) = PxF{1.f, fx, fy, 0.f};
        }
}

template void FlowCoarse<Px8>(const ConstView<Px8>&, const FlowArgs&, int, int*);
template void FlowCoarse<Px16>(const ConstView<Px16>&, const FlowArgs&, int, int*);
template void FlowCoarse<PxF>(const ConstView<PxF>&, const FlowArgs&, int, int*);
template void FlowRefine<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const FlowArgs&, int, int, int, int, int*,
                              int*, int*);
template void FlowRefine<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const FlowArgs&, int, int, int, int,
                               int*, int*, int*);
template void FlowRefine<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const FlowArgs&, int, int, int, int, int*,
                              int*, int*);
template void FlowEstimate<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const FlowArgs&, const View<PxF>&);
template void FlowEstimate<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const FlowArgs&, const View<PxF>&);
template void FlowEstimate<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const FlowArgs&, const View<PxF>&);

}  // namespace mrd
