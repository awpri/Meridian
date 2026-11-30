#include "mrd/pointops.h"

namespace mrd {
namespace {

// Mirrored in effects/threshold/kernels/threshold.kernel — keep in sync.
inline float ThresholdCurve(float luma, float level, float softness, bool invert) {
    const float e0 = level - softness;
    const float e1 = level + softness;
    float t;
    if (e1 - e0 < 1e-6f) {
        t = luma >= level ? 1.f : 0.f;
    } else {
        float u = (luma - e0) / (e1 - e0);
        u = u < 0.f ? 0.f : (u > 1.f ? 1.f : u);
        t = u * u * (3.f - 2.f * u);
    }
    return invert ? 1.f - t : t;
}

}  // namespace

template <class P>
void ThresholdRender(const ConstView<P>& src, const View<P>& dst, const ThresholdArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const F4 s = Traits<P>::load(src.at(x + args.origin_x, y + args.origin_y));
            const float t = ThresholdCurve(Luma709(s), args.level, args.softness, args.invert);
            dst.at(x, y) = Traits<P>::store(F4{t, t, t, s.a});
        }
    }
}

template void ThresholdRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const ThresholdArgs&);
template void ThresholdRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const ThresholdArgs&);
template void ThresholdRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const ThresholdArgs&);

}  // namespace mrd
