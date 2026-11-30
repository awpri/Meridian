// mrd_core: Tier-3 warp renderers — each is the engine loop (mrd/warp.h)
// around one inverse map (mrd/warps.h).
#include "mrd/warps.h"

#include <cmath>

namespace mrd {

#define MRD_WARP_IMPL(FN, ARGS, MAP)                                                    \
    template <class P>                                                                  \
    void FN(const ConstView<P>& src, const View<P>& dst, const ARGS& args) {            \
        WarpBody(src, dst, args.c, [&](float lx, float ly, float* sx, float* sy) {      \
            MAP(args, lx, ly, sx, sy);                                                  \
        });                                                                             \
    }                                                                                   \
    template void FN<Px8>(const ConstView<Px8>&, const View<Px8>&, const ARGS&);        \
    template void FN<Px16>(const ConstView<Px16>&, const View<Px16>&, const ARGS&);     \
    template void FN<PxF>(const ConstView<PxF>&, const View<PxF>&, const ARGS&);

MRD_WARP_IMPL(TransformWarpRender, TransformWarpArgs, MapTransform)
MRD_WARP_IMPL(VortexWarpRender, VortexWarpArgs, MapVortex)
MRD_WARP_IMPL(WavesWarpRender, WavesWarpArgs, MapWaves)
MRD_WARP_IMPL(PuddleWarpRender, PuddleWarpArgs, MapPuddle)
MRD_WARP_IMPL(FisheyeWarpRender, FisheyeWarpArgs, MapFisheye)
MRD_WARP_IMPL(MagnifyWarpRender, MagnifyWarpArgs, MapMagnify)
MRD_WARP_IMPL(PolarWarpRender, PolarWarpArgs, MapPolar)
MRD_WARP_IMPL(HomographyWarpRender, HomographyWarpArgs, MapHomography)
MRD_WARP_IMPL(BubbleWarpRender, BubbleWarpArgs, MapBubble)
MRD_WARP_IMPL(EdgeStretchRender, EdgeStretchArgs, MapEdgeStretch)
MRD_WARP_IMPL(TileScrambleRender, TileScrambleArgs, MapTileScramble)
MRD_WARP_IMPL(DropsWarpRender, DropsWarpArgs, MapDrops)
MRD_WARP_IMPL(MirrorWarpRender, MirrorWarpArgs, MapMirror)
#undef MRD_WARP_IMPL

// ---- maps with loops/hashes (out of line; kernels mirror these) ----

void MapBubble(const BubbleWarpArgs& a, float lx, float ly, float* sx, float* sy) {
    const float fx = lx * a.inv_dsx, fy = ly * a.inv_dsy;
    float ox = 0.f, oy = 0.f;
    for (int i = 0; i < a.count; ++i) {
        const float nx = Fbm01(fx - a.shx[i], fy - a.shy[i], a.cell[i], a.salt[i], a.octaves[i]);
        const float ny = Fbm01(fx - a.shx[i], fy - a.shy[i], a.cell[i], a.salt[i] ^ 0x68E31DA4u,
                               a.octaves[i]);
        ox += (nx - 0.5f) * 2.f * a.amp[i];
        oy += (ny - 0.5f) * 2.f * a.amp[i];
    }
    *sx = lx + ox * a.dsx;
    *sy = ly + oy * a.dsy;
}

void MapTileScramble(const TileScrambleArgs& a, float lx, float ly, float* sx, float* sy) {
    const float fx = lx * a.inv_dsx, fy = ly * a.inv_dsy;
    const float tix = std::floor(fx / a.tw), tiy = std::floor(fy / a.th);
    const uint32_t ui = (uint32_t)(int32_t)tix, uj = (uint32_t)(int32_t)tiy;
    const float ox = (Hash01(ui, uj, a.salt) * 2.f - 1.f) * a.amount;
    const float oy = (Hash01(ui, uj, a.salt ^ 0x51ED2701u) * 2.f - 1.f) * a.amount;
    float qx = fx, qy = fy;
    if (a.flip) {
        // Mirror within the tile: x -> x0 + (x1 - x), per random bit.
        const uint32_t bits = Hash32(ui, uj, a.salt ^ 0x1B56C4E9u);
        if (bits & 1u) qx = (tix * 2.f + 1.f) * a.tw - fx;
        if (bits & 2u) qy = (tiy * 2.f + 1.f) * a.th - fy;
    }
    *sx = (qx + ox) * a.dsx;
    *sy = (qy + oy) * a.dsy;
}

bool SquareToQuad(const double q[8], double m[9]) {
    // Heckbert: unit square (0,0)(1,0)(1,1)(0,1) -> q0 q1 q2 q3.
    const double x0 = q[0], y0 = q[1], x1 = q[2], y1 = q[3];
    const double x2 = q[4], y2 = q[5], x3 = q[6], y3 = q[7];
    const double sx = x0 - x1 + x2 - x3, sy = y0 - y1 + y2 - y3;
    double a, b, c, d, e, f, g, h;
    if (std::fabs(sx) < 1e-12 && std::fabs(sy) < 1e-12) {
        a = x1 - x0; b = x3 - x0; c = x0;
        d = y1 - y0; e = y3 - y0; f = y0;
        g = 0.0; h = 0.0;
    } else {
        const double dx1 = x1 - x2, dx2 = x3 - x2, dy1 = y1 - y2, dy2 = y3 - y2;
        const double den = dx1 * dy2 - dx2 * dy1;
        if (std::fabs(den) < 1e-12) return false;
        g = (sx * dy2 - dx2 * sy) / den;
        h = (dx1 * sy - sx * dy1) / den;
        a = x1 - x0 + g * x1; b = x3 - x0 + h * x3; c = x0;
        d = y1 - y0 + g * y1; e = y3 - y0 + h * y3; f = y0;
    }
    m[0] = a; m[1] = b; m[2] = c;
    m[3] = d; m[4] = e; m[5] = f;
    m[6] = g; m[7] = h; m[8] = 1.0;
    return true;
}

bool Invert3x3(const double m[9], double r[9]) {
    const double c00 = m[4] * m[8] - m[5] * m[7];
    const double c01 = m[5] * m[6] - m[3] * m[8];
    const double c02 = m[3] * m[7] - m[4] * m[6];
    const double det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (std::fabs(det) < 1e-18) return false;
    const double id = 1.0 / det;
    r[0] = c00 * id;
    r[1] = (m[2] * m[7] - m[1] * m[8]) * id;
    r[2] = (m[1] * m[5] - m[2] * m[4]) * id;
    r[3] = c01 * id;
    r[4] = (m[0] * m[8] - m[2] * m[6]) * id;
    r[5] = (m[2] * m[3] - m[0] * m[5]) * id;
    r[6] = c02 * id;
    r[7] = (m[1] * m[6] - m[0] * m[7]) * id;
    r[8] = (m[0] * m[4] - m[1] * m[3]) * id;
    return true;
}

bool PerspectivePlaneInverse(double fw, double fh, double cx, double cy, double t, double sw,
                             double ro, double D, double sc, double inv[9]) {
    const double ct = std::cos(t), st = std::sin(t), cw = std::cos(sw), sww = std::sin(sw);
    const double cr = std::cos(ro), sr = std::sin(ro);
    const double rx[9] = {1, 0, 0, 0, ct, -st, 0, st, ct};
    const double ry[9] = {cw, 0, sww, 0, 1, 0, -sww, 0, cw};
    const double rz[9] = {cr, -sr, 0, sr, cr, 0, 0, 0, 1};
    double t1[9], R[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            t1[i * 3 + j] = ry[i * 3] * rx[j] + ry[i * 3 + 1] * rx[3 + j] + ry[i * 3 + 2] * rx[6 + j];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            R[i * 3 + j] = rz[i * 3] * t1[j] + rz[i * 3 + 1] * t1[3 + j] + rz[i * 3 + 2] * t1[6 + j];
    const double r1[3] = {R[0] * sc, R[3] * sc, R[6] * sc};
    const double r2[3] = {R[1] * sc, R[4] * sc, R[7] * sc};
    const double tv[3] = {-r1[0] * fw * 0.5 - r2[0] * fh * 0.5, -r1[1] * fw * 0.5 - r2[1] * fh * 0.5,
                          D - r1[2] * fw * 0.5 - r2[2] * fh * 0.5};
    double h[9];
    for (int c = 0; c < 3; ++c) {
        const double c0 = c == 0 ? r1[0] : c == 1 ? r2[0] : tv[0];
        const double c1 = c == 0 ? r1[1] : c == 1 ? r2[1] : tv[1];
        const double c2 = c == 0 ? r1[2] : c == 1 ? r2[2] : tv[2];
        h[c] = D * c0 + cx * c2;
        h[3 + c] = D * c1 + cy * c2;
        h[6 + c] = c2;
    }
    if (!Invert3x3(h, inv)) return false;
    if (inv[8] < 0.0) {
        for (int i = 0; i < 9; ++i) inv[i] = -inv[i];
    }
    return true;
}

void ChromaWarpNorms(int bands, float* nr, float* ng, float* nb) {
    float sr = 0.f, sg = 0.f, sb = 0.f;
    for (int i = 0; i < bands; ++i) {
        float wr, wg, wb;
        ChromaBandWeights(((float)i + 0.5f) / (float)bands, &wr, &wg, &wb);
        sr += wr;
        sg += wg;
        sb += wb;
    }
    *nr = sr > 0.f ? 1.f / sr : 0.f;
    *ng = sg > 0.f ? 1.f / sg : 0.f;
    *nb = sb > 0.f ? 1.f / sb : 0.f;
}

// Chroma warp: one sample per band, custom accumulation (not WarpBody).
template <class P>
void ChromaWarpRender(const ConstView<P>& src, const View<P>& dst, const ChromaWarpArgs& a) {
    const WarpCommon& c = a.c;
    const float inv_n = 1.f / (float)a.bands;
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const float lx = c.layer_x0 + (float)x + 0.5f;
            const float ly = c.layer_y0 + (float)y + 0.5f;
            const float dx = lx - a.cx, dy = ly - a.cy;
            float pr = 0.f, pg = 0.f, pb = 0.f, pa = 0.f;
            for (int i = 0; i < a.bands; ++i) {
                const float t = ((float)i + 0.5f) * inv_n;
                const float sc = a.s0 + (a.s1 - a.s0) * t;
                const float th = a.r0 + (a.r1 - a.r0) * t;
                const float cs = std::cos(th) / sc, sn = std::sin(th) / sc;
                const float sx = a.cx + cs * dx + sn * dy;
                const float sy = a.cy - sn * dx + cs * dy;
                const F4 s = WarpSample(src, sx - c.src_x0, sy - c.src_y0, c.edge);
                float wr, wg, wb;
                ChromaBandWeights(t, &wr, &wg, &wb);
                pr += s.r * s.a * wr;
                pg += s.g * s.a * wg;
                pb += s.b * s.a * wb;
                pa += s.a;
            }
            const float oa = pa * inv_n;
            const float inv = oa > 1e-9f ? 1.f / oa : 0.f;
            dst.at(x, y) = Traits<P>::store(
                F4{pr * a.norm_r * inv, pg * a.norm_g * inv, pb * a.norm_b * inv, oa});
        }
    }
}
template void ChromaWarpRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const ChromaWarpArgs&);
template void ChromaWarpRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const ChromaWarpArgs&);
template void ChromaWarpRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const ChromaWarpArgs&);

// Puff: the map reads the source (luma gradient), so it runs its own loop.
template <class P>
static float PuffLuma(const ConstView<P>& src, float sx, float sy) {
    const F4 s = WarpSample(src, sx, sy, WarpEdge::Hold);
    return (0.2126f * s.r + 0.7152f * s.g + 0.0722f * s.b) * s.a;
}
template <class P>
void PuffWarpRender(const ConstView<P>& src, const View<P>& dst, const PuffWarpArgs& a) {
    WarpBody(src, dst, a.c, [&](float lx, float ly, float* sx, float* sy) {
        const float qx = lx - a.c.src_x0, qy = ly - a.c.src_y0;  // source-local
        float gx = PuffLuma(src, qx + a.dist, qy) - PuffLuma(src, qx - a.dist, qy);
        float gy = PuffLuma(src, qx, qy + a.dist) - PuffLuma(src, qx, qy - a.dist);
        // Clamped so HDR luma can't push past the pad (|disp| <= amount/2).
        gx = gx < -1.f ? -1.f : (gx > 1.f ? 1.f : gx);
        gy = gy < -1.f ? -1.f : (gy > 1.f ? 1.f : gy);
        *sx = lx + a.amount_x * 0.5f * gx;
        *sy = ly + a.amount_y * 0.5f * gy;
    });
}
template void PuffWarpRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const PuffWarpArgs&);
template void PuffWarpRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const PuffWarpArgs&);
template void PuffWarpRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const PuffWarpArgs&);

}  // namespace mrd
