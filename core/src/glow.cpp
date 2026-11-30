#include "mrd/glow.h"

#include <algorithm>
#include <vector>

#include "mrd/blur.h"

namespace mrd {
namespace {

inline float Clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

}  // namespace

template <class P>
void GlowRender(const ConstView<P>& src, const View<P>& dst, const GlowArgs& args) {
    // 1. Highlight extraction over the full checked-out source.
    std::vector<PxF> hi((size_t)src.w * src.h);
    for (int y = 0; y < src.h; ++y) {
        const P* row = src.row(y);
        PxF* out = &hi[(size_t)y * src.w];
        for (int x = 0; x < src.w; ++x) {
            const F4 s = Traits<P>::load(row[x]);
            F4 h;
            h.r = std::max(s.r - args.threshold, 0.f) * s.a;
            h.g = std::max(s.g - args.threshold, 0.f) * s.a;
            h.b = std::max(s.b - args.threshold, 0.f) * s.a;
            h.a = std::min(std::max(h.r, std::max(h.g, h.b)), 1.f);
            out[x] = Traits<PxF>::store(h);
        }
    }
    const ConstView<PxF> hi_v{hi.data(), src.w, src.h, (std::ptrdiff_t)(src.w * sizeof(PxF))};

    // 2. Blur the highlights into a dst-sized plane (Transparent edges).
    std::vector<PxF> glow((size_t)dst.w * dst.h);
    const View<PxF> glow_v{glow.data(), dst.w, dst.h, (std::ptrdiff_t)(dst.w * sizeof(PxF))};
    BlurArgs bargs;
    bargs.width_x = args.width_x;
    bargs.width_y = args.width_y;
    bargs.filter = BlurFilter::Gauss;
    bargs.edge = EdgeMode::Transparent;
    bargs.origin_x = args.origin_x;
    bargs.origin_y = args.origin_y;
    BlurRender(hi_v, glow_v, bargs);

    // 3. Composite. dst may extend beyond src (bounds-growing): outside, s = 0.
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const int sx = x + args.origin_x;
            const int sy = y + args.origin_y;
            F4 s{};
            if (sx >= 0 && sy >= 0 && sx < src.w && sy < src.h) {
                s = Traits<P>::load(src.at(sx, sy));
            }
            const F4 g = Traits<PxF>::load(glow_v.at(x, y));

            const float gpr = g.r * args.intensity;
            const float gpg = g.g * args.intensity;
            const float gpb = g.b * args.intensity;
            const float ga = std::min(g.a * args.intensity, 1.f);

            const float spr = s.r * s.a, spg = s.g * s.a, spb = s.b * s.a;

            float opr, opg, opb;
            if (args.mode == GlowMode::Screen) {
                const float cr = Clamp01(spr), cg = Clamp01(spg), cb = Clamp01(spb);
                const float dr = Clamp01(gpr), dg = Clamp01(gpg), db = Clamp01(gpb);
                opr = cr + dr - cr * dr;
                opg = cg + dg - cg * dg;
                opb = cb + db - cb * db;
            } else {  // Add (HDR-safe)
                opr = spr + gpr;
                opg = spg + gpg;
                opb = spb + gpb;
            }

            F4 o;
            o.a = s.a + ga * (1.f - s.a);
            const float inv = 1.f / std::max(o.a, 1e-6f);
            o.r = opr * inv;
            o.g = opg * inv;
            o.b = opb * inv;
            dst.at(x, y) = Traits<P>::store(o);
        }
    }
}

template void GlowRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const GlowArgs&);
template void GlowRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const GlowArgs&);
template void GlowRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const GlowArgs&);

}  // namespace mrd
