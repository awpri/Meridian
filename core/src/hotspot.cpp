// mrd_core: hotspot finder (see mrd/hotspot.h). Device mirror:
// core/kernels/mrd_hotspot_device.h — same statements, same order.
#include "mrd/hotspot.h"

#include "mrd/zap.h"

namespace mrd {

template <class P>
float HotspotLuma(const ConstView<P>& v, const HotspotArgs& a, int i, int j) {
    const int px = HotspotGridPos(i, a.gx, a.lw) - a.cx0, py = HotspotGridPos(j, a.gy, a.lh) - a.cy0;
    const int b = a.box < 0 ? 0 : (a.box > kHotspotMaxBox ? kHotspotMaxBox : a.box);
    float s = 0.f;
    for (int dy = -b; dy <= b; ++dy)
        for (int dx = -b; dx <= b; ++dx) {
            const int tx = px + dx, ty = py + dy;
            if (tx < 0 || ty < 0 || tx >= v.w || ty >= v.h) continue;
            const F4 c = Traits<P>::load(v.at(tx, ty));
            s += (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) * c.a;
        }
    return s / (float)((2 * b + 1) * (2 * b + 1));
}

template <class P>
int FindHotspots(const ConstView<P>& v, const HotspotArgs& a, int n, int sep, float* x, float* y, float* lmax) {
    const int nn = n < 1 ? 1 : (n > kHotspotMaxSpots ? kHotspotMaxSpots : n);
    int fi[kHotspotMaxSpots] = {}, fj[kHotspotMaxSpots] = {};
    int count = 0;
    for (int k = 0; k < nn; ++k) {
        int bi = 0, bj = 0;
        float best = -1e30f;
        for (int j = 0; j < a.gy; ++j)
            for (int i = 0; i < a.gx; ++i) {
                bool near = false;
                for (int q = 0; q < count; ++q) {
                    const int di = i - fi[q], dj = j - fj[q];
                    if ((di < 0 ? -di : di) <= sep && (dj < 0 ? -dj : dj) <= sep) near = true;
                }
                if (near) continue;
                const float l = HotspotLuma(v, a, i, j);
                if (l > best) {
                    best = l;
                    bi = i;
                    bj = j;
                }
            }
        if (k > 0 && !(best > 0.f)) break;
        float sw = 0.f, sx = 0.f, sy = 0.f;
        const float thr = 0.5f * best;
        for (int j = bj - 2; j <= bj + 2; ++j)
            for (int i = bi - 2; i <= bi + 2; ++i) {
                if (i < 0 || j < 0 || i >= a.gx || j >= a.gy) continue;
                const float w = HotspotLuma(v, a, i, j) - thr;
                if (w <= 0.f) continue;
                sw += w;
                sx += w * ((float)HotspotGridPos(i, a.gx, a.lw) + 0.5f);
                sy += w * ((float)HotspotGridPos(j, a.gy, a.lh) + 0.5f);
            }
        if (best > 0.f && sw > 0.f) {
            x[k] = sx / sw;
            y[k] = sy / sw;
        } else {
            x[k] = (float)a.lw * 0.5f;
            y[k] = (float)a.lh * 0.5f;
        }
        lmax[k] = best > 0.f ? best : 0.f;
        fi[count] = bi;
        fj[count] = bj;
        ++count;
    }
    return count;
}

template <class P>
void FindHotspot(const ConstView<P>& v, const HotspotArgs& a, float* x, float* y, float* lmax) {
    FindHotspots(v, a, 1, 0, x, y, lmax);
}

template <class P>
void TrackedFlaresRender(const ConstView<P>& src, const View<P>& dst, const GatherArgs& base, int n, const float* x,
                         const float* y, const float* fade, float ox, float oy, bool only) {
    GatherArgs fa[kHotspotMaxSpots];
    const int nn = n < 0 ? 0 : (n > kHotspotMaxSpots ? kHotspotMaxSpots : n);
    for (int k = 0; k < nn; ++k) {
        fa[k] = base;
        fa[k].p[0] = x[k] + ox;
        fa[k].p[1] = y[k] + oy;
        fa[k].p[4] = base.p[4] * fade[k];
        fa[k].p[28] = 1.f;
    }
    for (int j = 0; j < dst.h; ++j)
        for (int i = 0; i < dst.w; ++i) {
            float r = 0.f, g = 0.f, b = 0.f;
            for (int k = 0; k < nn; ++k) {
                const F4 L = GatherPixel(src, fa[k], i, j);
                r += L.r * L.a;
                g += L.g * L.a;
                b += L.b * L.a;
            }
            const int sx = i + base.origin_x, sy = j + base.origin_y;
            const F4 S = sx >= 0 && sy >= 0 && sx < src.w && sy < src.h ? Traits<P>::load(src.at(sx, sy)) : F4{};
            dst.at(i, j) = Traits<P>::store(ZapLightOver(S, r, g, b, only));
        }
}

template float HotspotLuma<PxF>(const ConstView<PxF>&, const HotspotArgs&, int, int);
template void FindHotspot<Px8>(const ConstView<Px8>&, const HotspotArgs&, float*, float*, float*);
template void FindHotspot<Px16>(const ConstView<Px16>&, const HotspotArgs&, float*, float*, float*);
template void FindHotspot<PxF>(const ConstView<PxF>&, const HotspotArgs&, float*, float*, float*);
template int FindHotspots<Px8>(const ConstView<Px8>&, const HotspotArgs&, int, int, float*, float*, float*);
template int FindHotspots<Px16>(const ConstView<Px16>&, const HotspotArgs&, int, int, float*, float*, float*);
template int FindHotspots<PxF>(const ConstView<PxF>&, const HotspotArgs&, int, int, float*, float*, float*);
template void TrackedFlaresRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const GatherArgs&, int, const float*,
                                       const float*, const float*, float, float, bool);
template void TrackedFlaresRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const GatherArgs&, int,
                                        const float*, const float*, const float*, float, float, bool);
template void TrackedFlaresRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const GatherArgs&, int, const float*,
                                       const float*, const float*, float, float, bool);

}  // namespace mrd
