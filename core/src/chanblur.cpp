// mrd_core: separable per-channel blur engine (mrd/chanblur.h). Device mirror:
// core/kernels/mrd_chanblur_device.h — same statements, same order.
#include "mrd/chanblur.h"

#include <vector>

#include "mrd/gather.h"

namespace mrd {
namespace {

template <class P>
inline F4 CbTap(const ConstView<P>& s, int ix, int iy, WarpEdge e) {
    const int tx = WarpTap(ix, s.w, e), ty = WarpTap(iy, s.h, e);
    if (tx < 0 || ty < 0) return F4{};
    return Traits<P>::load(s.at(tx, ty));
}

// H pass for intermediate pixel (x, y) (y relative to dst row 0; may be in
// the apron): src index (x + origin_x, y + origin_y).
template <class P>
F4 ChanBlurH(const ConstView<P>& src, const ChanBlurArgs& a, int x, int y) {
    const int sx = x + a.origin_x, sy = y + a.origin_y;
    float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f, w0 = 0.f, w1 = 0.f, w2 = 0.f, w3 = 0.f;
    for (int k = -a.rx; k <= a.rx; ++k) {
        const F4 v = ChanBlurPreT(CbTap(src, sx + k, sy, a.edge), a.pre);
        const float k0 = GatherBlurWeight(k, a.wx[0], a.filter);
        const float k1 = GatherBlurWeight(k, a.wx[1], a.filter);
        const float k2 = GatherBlurWeight(k, a.wx[2], a.filter);
        const float k3 = GatherBlurWeight(k, a.wx[3], a.filter);
        s0 += k0 * v.r;
        s1 += k1 * v.g;
        s2 += k2 * v.b;
        s3 += k3 * v.a;
        w0 += k0;
        w1 += k1;
        w2 += k2;
        w3 += k3;
    }
    return F4{w0 > 0.f ? s0 / w0 : 0.f, w1 > 0.f ? s1 / w1 : 0.f, w2 > 0.f ? s2 / w2 : 0.f,
              w3 > 0.f ? s3 / w3 : 0.f};
}

template <class P>
F4 ChanBlurV(const std::vector<F4>& inter, int iw, const ConstView<P>& src, const ChanBlurArgs& a,
             int x, int y) {
    float s0 = 0.f, s1 = 0.f, s2 = 0.f, s3 = 0.f, w0 = 0.f, w1 = 0.f, w2 = 0.f, w3 = 0.f;
    for (int k = -a.ry; k <= a.ry; ++k) {
        const F4& v = inter[(size_t)(y + a.ry + k) * iw + x];
        const float k0 = GatherBlurWeight(k, a.wy[0], a.filter);
        const float k1 = GatherBlurWeight(k, a.wy[1], a.filter);
        const float k2 = GatherBlurWeight(k, a.wy[2], a.filter);
        const float k3 = GatherBlurWeight(k, a.wy[3], a.filter);
        s0 += k0 * v.r;
        s1 += k1 * v.g;
        s2 += k2 * v.b;
        s3 += k3 * v.a;
        w0 += k0;
        w1 += k1;
        w2 += k2;
        w3 += k3;
    }
    float c0 = w0 > 0.f ? s0 / w0 : 0.f, c1 = w1 > 0.f ? s1 / w1 : 0.f;
    float c2 = w2 > 0.f ? s2 / w2 : 0.f, c3 = w3 > 0.f ? s3 / w3 : 0.f;
    if (a.post == kCbPostUnpremultiply) {
        const float inv = c3 > 1e-9f ? 1.f / c3 : 0.f;
        c0 = c0 * inv;
        c1 = c1 * inv;
        c2 = c2 * inv;
    } else if (a.post == kCbPostRGB) {
        const float yy = c0 * a.q[0], cb = c1 * a.q[1], cr = c2 * a.q[1];
        const float r = yy + 1.5748f * cr;
        const float b = yy + 1.8556f * cb;
        const float g = (yy - 0.2126f * r - 0.0722f * b) / 0.7152f;
        c0 = r;
        c1 = g;
        c2 = b;
    }
    if (a.combine == kCbCombineSoftFocus) {
        const F4 o = CbTap(src, x + a.origin_x, y + a.origin_y, a.edge);
        // Bloom: the blurred color, weighted by how far its luma clears the
        // threshold (hue-preserving; no per-channel clipping shifts).
        const float lum = 0.2126f * c0 + 0.7152f * c1 + 0.0722f * c2;
        const float hk = lum - a.q[3] > 0.f ? (lum - a.q[3]) * a.q[4] : 0.f;
        c0 = o.r + (c0 - o.r) * a.q[2] + c0 * hk;
        c1 = o.g + (c1 - o.g) * a.q[2] + c1 * hk;
        c2 = o.b + (c2 - o.b) * a.q[2] + c2 * hk;
        c3 = o.a + (c3 - o.a) * a.q[2];
    }
    return F4{c0, c1, c2, c3};
}

}  // namespace

template <class P>
void ChanBlurRender(const ConstView<P>& src, const View<P>& dst, const ChanBlurArgs& args) {
    const int iw = dst.w, ih = dst.h + 2 * args.ry;
    std::vector<F4> inter((size_t)iw * ih);
    for (int y = 0; y < ih; ++y)
        for (int x = 0; x < iw; ++x) inter[(size_t)y * iw + x] = ChanBlurH(src, args, x, y - args.ry);
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x)
            dst.at(x, y) = Traits<P>::store(ChanBlurV(inter, iw, src, args, x, y));
}

template void ChanBlurRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const ChanBlurArgs&);
template void ChanBlurRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const ChanBlurArgs&);
template void ChanBlurRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const ChanBlurArgs&);

}  // namespace mrd
