#include "mrd/color.h"

#include <cmath>

namespace mrd {
namespace {

constexpr float kR = 0.2126f, kG = 0.7152f, kB = 0.0722f;
constexpr float kCbScale = 1.8556f;  // 2 * (1 - kB)
constexpr float kCrScale = 1.5748f;  // 2 * (1 - kR)

}  // namespace

ColorTuneArgs MakeColorTune(float hue_deg, float saturation, float brightness, float contrast) {
    ColorTuneArgs a;
    const float rad = hue_deg * 0.01745329251994f;  // pi/180
    a.cos_sat = std::cos(rad) * saturation;
    a.sin_sat = std::sin(rad) * saturation;
    a.brightness = brightness;
    a.contrast = contrast;
    return a;
}

template <class P>
void ColorTuneRender(const ConstView<P>& src, const View<P>& dst, const ColorTuneArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const F4 s = Traits<P>::load(src.at(x + args.origin_x, y + args.origin_y));

            const float Y = s.r * kR + s.g * kG + s.b * kB;
            const float Cb = (s.b - Y) / kCbScale;
            const float Cr = (s.r - Y) / kCrScale;

            const float Y2 = (Y - 0.5f) * args.contrast + 0.5f + args.brightness;
            const float Cb2 = Cb * args.cos_sat - Cr * args.sin_sat;
            const float Cr2 = Cb * args.sin_sat + Cr * args.cos_sat;

            F4 o;
            o.r = Y2 + kCrScale * Cr2;
            o.b = Y2 + kCbScale * Cb2;
            o.g = (Y2 - kR * o.r - kB * o.b) / kG;
            o.a = s.a;
            dst.at(x, y) = Traits<P>::store(o);
        }
    }
}

template void ColorTuneRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const ColorTuneArgs&);
template void ColorTuneRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const ColorTuneArgs&);
template void ColorTuneRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const ColorTuneArgs&);

}  // namespace mrd
