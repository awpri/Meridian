#include "mrd/gradient.h"

#include <cmath>

namespace mrd {

template <class P>
void GradientRadialRender(const ConstView<P>& src, const View<P>& dst,
                          const RadialGradientArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        const float py = args.layer_y0 + (float)y + 0.5f;
        for (int x = 0; x < dst.w; ++x) {
            const float px = args.layer_x0 + (float)x + 0.5f;
            const float dx = px - args.cx;
            const float dy = py - args.cy;
            float t = std::sqrt(dx * dx + dy * dy) * args.inv_radius;
            t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
            if (args.falloff == GradientFalloff::Smooth) {
                t = t * t * (3.f - 2.f * t);
            }

            const F4 s = Traits<P>::load(src.at(x + args.origin_x, y + args.origin_y));
            const float gr = args.inner[0] + (args.outer[0] - args.inner[0]) * t;
            const float gg = args.inner[1] + (args.outer[1] - args.inner[1]) * t;
            const float gb = args.inner[2] + (args.outer[2] - args.inner[2]) * t;

            // Blend PREMULTIPLIED against the (opaque) gradient — same bug
            // class as the transition white-box fix: straight lerp against a
            // differing-alpha source dims the gradient over transparency.
            F4 o;
            if (args.blend <= 0.f) {
                o = s;
            } else if (args.blend >= 1.f) {
                o = F4{gr, gg, gb, 1.f};
            } else {
                const float pr = s.r * s.a + (gr - s.r * s.a) * args.blend;
                const float pg = s.g * s.a + (gg - s.g * s.a) * args.blend;
                const float pb = s.b * s.a + (gb - s.b * s.a) * args.blend;
                const float oa = s.a + (1.f - s.a) * args.blend;
                const float inv = oa > 1e-6f ? 1.f / oa : 0.f;
                o = F4{pr * inv, pg * inv, pb * inv, oa};
            }
            dst.at(x, y) = Traits<P>::store(o);
        }
    }
}

template void GradientRadialRender<Px8>(const ConstView<Px8>&, const View<Px8>&,
                                        const RadialGradientArgs&);
template void GradientRadialRender<Px16>(const ConstView<Px16>&, const View<Px16>&,
                                         const RadialGradientArgs&);
template void GradientRadialRender<PxF>(const ConstView<PxF>&, const View<PxF>&,
                                        const RadialGradientArgs&);

}  // namespace mrd
