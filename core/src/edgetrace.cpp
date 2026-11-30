#include "mrd/edgetrace.h"

#include <algorithm>
#include <cmath>

#include "mrd/pointops.h"  // Luma709

namespace mrd {
namespace {

template <class P>
float LumaAt(const ConstView<P>& src, int x, int y) {
    x = std::min(std::max(x, 0), src.w - 1);
    y = std::min(std::max(y, 0), src.h - 1);
    return Luma709(Traits<P>::load(src.at(x, y)));
}

}  // namespace

template <class P>
void EdgeTraceRender(const ConstView<P>& src, const View<P>& dst, const EdgeTraceArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const int sx = x + args.origin_x;
            const int sy = y + args.origin_y;

            const float l00 = LumaAt(src, sx - 1, sy - 1);
            const float l10 = LumaAt(src, sx, sy - 1);
            const float l20 = LumaAt(src, sx + 1, sy - 1);
            const float l01 = LumaAt(src, sx - 1, sy);
            const float l21 = LumaAt(src, sx + 1, sy);
            const float l02 = LumaAt(src, sx - 1, sy + 1);
            const float l12 = LumaAt(src, sx, sy + 1);
            const float l22 = LumaAt(src, sx + 1, sy + 1);

            const float gx = (l20 + 2.f * l21 + l22) - (l00 + 2.f * l01 + l02);
            const float gy = (l02 + 2.f * l12 + l22) - (l00 + 2.f * l10 + l20);
            const float mag = std::sqrt(gx * gx + gy * gy) * 0.25f * args.strength;

            const F4 s = Traits<P>::load(src.at(std::min(std::max(sx, 0), src.w - 1),
                                                std::min(std::max(sy, 0), src.h - 1)));
            F4 o;
            o.a = s.a;
            switch (args.mode) {
                case EdgeTraceMode::BlackOnWhite: {
                    const float v = 1.f - std::min(mag, 1.f);
                    o.r = o.g = o.b = v;
                    break;
                }
                case EdgeTraceMode::OverSource:
                    o.r = s.r + mag;
                    o.g = s.g + mag;
                    o.b = s.b + mag;
                    break;
                case EdgeTraceMode::WhiteOnBlack:
                default:
                    o.r = o.g = o.b = mag;
                    break;
            }
            dst.at(x, y) = Traits<P>::store(o);
        }
    }
}

template void EdgeTraceRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const EdgeTraceArgs&);
template void EdgeTraceRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const EdgeTraceArgs&);
template void EdgeTraceRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const EdgeTraceArgs&);

}  // namespace mrd
