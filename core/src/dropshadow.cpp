#include "mrd/dropshadow.h"

#include <algorithm>
#include <vector>

#include "mrd/blur.h"

namespace mrd {

template <class P>
void DropShadowRender(const ConstView<P>& src, const View<P>& dst, const DropShadowArgs& args) {
    // 1. Alpha matte over the full checked-out source (rgb 0 = black shadow).
    std::vector<PxF> matte((size_t)src.w * src.h);
    for (int y = 0; y < src.h; ++y) {
        const P* row = src.row(y);
        PxF* out = &matte[(size_t)y * src.w];
        for (int x = 0; x < src.w; ++x) {
            const F4 s = Traits<P>::load(row[x]);
            out[x] = PxF{s.a, 0.f, 0.f, 0.f};
        }
    }
    const ConstView<PxF> matte_v{matte.data(), src.w, src.h,
                                 (std::ptrdiff_t)(src.w * sizeof(PxF))};

    // 2. Blur the matte into a dst-sized plane, sampled at the shadow offset:
    // shadow(p) = blur(matte)(p - offset), folded into the blur origin.
    std::vector<PxF> sh((size_t)dst.w * dst.h);
    const View<PxF> sh_v{sh.data(), dst.w, dst.h, (std::ptrdiff_t)(dst.w * sizeof(PxF))};
    BlurArgs bargs;
    bargs.width_x = args.softness_x;
    bargs.width_y = args.softness_y;
    bargs.filter = BlurFilter::Gauss;
    bargs.edge = EdgeMode::Transparent;
    bargs.origin_x = args.origin_x - args.offset_x;
    bargs.origin_y = args.origin_y - args.offset_y;
    BlurRender(matte_v, sh_v, bargs);

    // 3. Composite: source over black shadow (dst may extend beyond src).
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const float sh_a = Traits<PxF>::load(sh_v.at(x, y)).a * args.opacity;

            if (args.shadow_only) {
                dst.at(x, y) = Traits<P>::store(F4{0.f, 0.f, 0.f, sh_a});
                continue;
            }

            const int sx = x + args.origin_x;
            const int sy = y + args.origin_y;
            F4 s{};
            if (sx >= 0 && sy >= 0 && sx < src.w && sy < src.h) {
                s = Traits<P>::load(src.at(sx, sy));
            }

            F4 o;
            o.a = s.a + sh_a * (1.f - s.a);
            const float inv = 1.f / std::max(o.a, 1e-6f);
            o.r = s.r * s.a * inv;
            o.g = s.g * s.a * inv;
            o.b = s.b * s.a * inv;
            dst.at(x, y) = Traits<P>::store(o);
        }
    }
}

template void DropShadowRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const DropShadowArgs&);
template void DropShadowRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const DropShadowArgs&);
template void DropShadowRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const DropShadowArgs&);

}  // namespace mrd
