// mrd_core: kernel-layer convolution (see mrd/convolve.h). GPU mirror:
// core/kernels/mrd_convolve_device.h (MrdConvWeight / the MrdConvolvePrep
// and MrdConvolve kernel bodies) — same order.
#include "mrd/convolve.h"

#include <cmath>
#include <vector>

#include "mrd/warp.h"

namespace mrd {
namespace {

float ConvWeight(const F4& c, int kind, int invert) {
    const float l = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
    float wv = kind == 1 ? c.a : (kind == 2 ? l : l * c.a);
    if (invert != 0) wv = 1.f - wv;
    return wv > 0.f ? wv : 0.f;
}

}  // namespace

template <class P>
float ConvolveWeights(const ConstView<P>& k, const ConvolveArgs& args, float* w) {
    const int r = args.r < 0 ? 0 : (args.r > kConvolveMaxRadius ? kConvolveMaxRadius : args.r);
    const int n = 2 * r + 1;
    float sum = 0.f;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            float wv;
            if (k.w <= 0) {
                const int dx = i - r, dy = j - r;
                wv = (float)(dx * dx + dy * dy) <= (float)(r * r) + 0.5f ? 1.f : 0.f;
            } else {
                const float sx = ((float)i + 0.5f) / (float)n * (float)k.w;
                const float sy = ((float)j + 0.5f) / (float)n * (float)k.h;
                wv = ConvWeight(WarpSample(k, sx, sy, WarpEdge::Hold), args.kind, args.invert);
            }
            w[j * n + i] = wv;
            sum += wv;
        }
    return sum;
}

template <class P>
void ConvolveRender(const ConstView<P>& a, const ConstView<P>& k, const View<P>& dst, const ConvolveArgs& args) {
    const int r = args.r < 0 ? 0 : (args.r > kConvolveMaxRadius ? kConvolveMaxRadius : args.r);
    const int n = 2 * r + 1;
    std::vector<float> w((size_t)n * n);
    ConvolveWeights(k, args, w.data());
    const float ig = 1.f / args.gamma;
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const int cx = x + args.origin_x, cy = y + args.origin_y;
            const F4 S = (cx >= 0 && cy >= 0 && cx < a.w && cy < a.h) ? Traits<P>::load(a.at(cx, cy)) : F4{};
            float ar = 0.f, ag = 0.f, ab = 0.f, aa = 0.f, ws = 0.f;
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const float wv = w[j * n + i];
                    ws += wv;
                    if (wv <= 0.f) continue;
                    const int tx = cx - (i - r), ty = cy - (j - r);
                    if (tx < 0 || ty < 0 || tx >= a.w || ty >= a.h) continue;
                    const F4 t = Traits<P>::load(a.at(tx, ty));
                    float tr = t.r > 0.f ? t.r : 0.f, tg = t.g > 0.f ? t.g : 0.f, tb = t.b > 0.f ? t.b : 0.f;
                    if (args.gamma != 1.f) {
                        tr = std::pow(tr, args.gamma);
                        tg = std::pow(tg, args.gamma);
                        tb = std::pow(tb, args.gamma);
                    }
                    const float k2 = t.a * wv;
                    ar += tr * k2;
                    ag += tg * k2;
                    ab += tb * k2;
                    aa += k2;
                }
            F4 o{};
            if (aa > 1e-9f && ws > 0.f) {
                float orr = ar / aa, og = ag / aa, ob = ab / aa;
                if (args.gamma != 1.f) {
                    orr = std::pow(orr, ig);
                    og = std::pow(og, ig);
                    ob = std::pow(ob, ig);
                }
                o = F4{orr * args.gain, og * args.gain, ob * args.gain, aa / ws};
            }
            dst.at(x, y) = Traits<P>::store(F4{S.r + (o.r - S.r) * args.mix, S.g + (o.g - S.g) * args.mix,
                                               S.b + (o.b - S.b) * args.mix, S.a + (o.a - S.a) * args.mix});
        }
}

template float ConvolveWeights<Px8>(const ConstView<Px8>&, const ConvolveArgs&, float*);
template float ConvolveWeights<Px16>(const ConstView<Px16>&, const ConvolveArgs&, float*);
template float ConvolveWeights<PxF>(const ConstView<PxF>&, const ConvolveArgs&, float*);
template void ConvolveRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const ConvolveArgs&);
template void ConvolveRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&, const ConvolveArgs&);
template void ConvolveRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const ConvolveArgs&);

}  // namespace mrd
