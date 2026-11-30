#include "mrd/vignette.h"

#include <algorithm>
#include <cmath>

namespace mrd {
namespace {

// Mirrored in effects/vignette/kernels/vignette.kernel — keep in sync.
inline float VignetteFactor(float px, float py, const VignetteArgs& a) {
    const float u = std::fabs((px - a.cx) * a.inv_rx);
    const float v = std::fabs((py - a.cy) * a.inv_ry);
    float d;
    if (a.exponent < 2.001f) {  // ellipse fast path (also the roundness >= 0 path)
        d = std::sqrt((u * u + v * v) * 0.5f);
    } else {                    // superellipse: boxier contours, corners still d ~= 1
        d = std::pow((std::pow(u, a.exponent) + std::pow(v, a.exponent)) * 0.5f,
                     1.f / a.exponent);
    }
    float t;
    if (a.outer - a.inner < 1e-6f) {
        t = d >= a.outer ? 1.f : 0.f;
    } else {
        float s = (d - a.inner) / (a.outer - a.inner);
        s = s < 0.f ? 0.f : (s > 1.f ? 1.f : s);
        t = s * s * (3.f - 2.f * s);
    }
    return 1.f - a.amount * t;
}

}  // namespace

VignetteArgs MakeVignette(float layer_w, float layer_h, float size, float feather,
                          float amount, float roundness) {
    VignetteArgs a;
    a.cx = layer_w * 0.5f;
    a.cy = layer_h * 0.5f;

    roundness = std::min(std::max(roundness, -1.f), 1.f);
    float rx = std::max(layer_w, 1.f) * 0.5f;
    float ry = std::max(layer_h, 1.f) * 0.5f;
    if (roundness > 0.f) {  // blend both radii toward their mean: circle at +1
        const float mean = (rx + ry) * 0.5f;
        rx += (mean - rx) * roundness;
        ry += (mean - ry) * roundness;
    }
    a.inv_rx = 1.f / rx;
    a.inv_ry = 1.f / ry;
    a.exponent = roundness < 0.f ? 2.f - 4.f * roundness : 2.f;  // up to 6 at -1

    a.outer = std::max(size, 1e-3f);
    a.inner = a.outer * (1.f - std::min(std::max(feather, 0.f), 1.f));
    a.amount = amount;
    return a;
}

template <class P>
void VignetteRender(const ConstView<P>& src, const View<P>& dst, const VignetteArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        const float py = args.layer_y0 + (float)y + 0.5f;
        for (int x = 0; x < dst.w; ++x) {
            const float px = args.layer_x0 + (float)x + 0.5f;
            const F4 s = Traits<P>::load(src.at(x + args.origin_x, y + args.origin_y));
            const float f = VignetteFactor(px, py, args);
            dst.at(x, y) = Traits<P>::store(F4{s.r * f, s.g * f, s.b * f, s.a});
        }
    }
}

template void VignetteRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const VignetteArgs&);
template void VignetteRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const VignetteArgs&);
template void VignetteRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const VignetteArgs&);

}  // namespace mrd
