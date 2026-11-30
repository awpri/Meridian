// mrd_core: the free-lens engine (see mrd/freelens.h). Device mirror:
// core/kernels/mrd_freelens_device.h — same statements, same order.
#include "mrd/freelens.h"

#include <cmath>

#include "mrd/zap.h"

namespace mrd {

float LensShape(const LensElement& e, float dx, float dy, float s) {
    const float sz = s > 1e-3f ? s : 1e-3f;
    const float r = std::sqrt(dx * dx + dy * dy) / sz;
    const float soft = e.soft < 0.f ? 0.f : (e.soft > 1.f ? 1.f : e.soft);
    if (e.kind == kLeGlow) return std::exp(-2.f * r * r);
    if (e.kind == kLeDisc || e.kind == kLePolygon) {
        float q = r;
        if (e.kind == kLePolygon) {
            const int n = e.sides < 3 ? 3 : (e.sides > 12 ? 12 : e.sides);
            float md = -1e30f;
            for (int k = 0; k < n; ++k) {
                const float th = e.rot + ((float)k + 0.5f) * 6.28318530717958647692f / (float)n;
                const float d = dx * std::cos(th) + dy * std::sin(th);
                md = d > md ? d : md;
            }
            q = md / (sz * std::cos(3.14159265358979f / (float)n));
        }
        const float e0 = 1.f - soft;
        if (q >= 1.f) return 0.f;
        if (q <= e0) return 1.f;
        const float t = (q - e0) / (1.f - e0);
        return 1.f - t * t * (3.f - 2.f * t);
    }
    if (e.kind == kLeRing) {
        const float w = soft > 0.02f ? soft : 0.02f;
        const float b = 1.f - std::fabs(r - 1.f) / w;
        return b > 0.f ? b * b : 0.f;
    }
    if (e.kind == kLeStreak) {
        const float ca = std::cos(e.rot), sa = std::sin(e.rot);
        const float al = (dx * ca + dy * sa) / sz;
        const float ac = (-dx * sa + dy * ca) / (0.02f * sz + 0.5f);
        return std::exp(-2.f * al * al) * std::exp(-2.f * ac * ac);
    }
    if (e.kind == kLeStar) {
        const int n = e.sides < 3 ? 3 : (e.sides > 12 ? 12 : e.sides);
        const float ang = std::atan2(dy, dx) - e.rot;
        const float c = std::fabs(std::cos(0.5f * (float)n * ang));
        return std::pow(c, 2.f + 30.f * (1.f - soft)) * std::exp(-r);
    }
    return 0.f;
}

template <class P>
void FreeLensRender(const ConstView<P>& src, const View<P>& dst, const FreeLensArgs& a) {
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const int sx = x + a.origin_x, sy = y + a.origin_y;
            const F4 S = sx >= 0 && sy >= 0 && sx < src.w && sy < src.h ? Traits<P>::load(src.at(sx, sy)) : F4{};
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            float gr = 0.f, gg = 0.f, gb = 0.f;
            for (int k = 0; k < kLensMaxElements; ++k) {
                const LensElement& e = a.e[k];
                if (e.kind <= kLeOff || e.inten == 0.f) continue;
                const float cx = a.lx + (a.px - a.lx) * e.pos, cy = a.ly + (a.py - a.ly) * e.pos;
                const float dx = lx - cx, dy = ly - cy;
                const float k2 = e.inten * a.bright;
                gr += LensShape(e, dx, dy, e.size * (1.f - e.disp)) * e.col[0] * k2;
                gg += LensShape(e, dx, dy, e.size) * e.col[1] * k2;
                gb += LensShape(e, dx, dy, e.size * (1.f + e.disp)) * e.col[2] * k2;
            }
            dst.at(x, y) = Traits<P>::store(ZapLightOver(S, gr, gg, gb, a.only != 0));
        }
}

template void FreeLensRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const FreeLensArgs&);
template void FreeLensRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const FreeLensArgs&);
template void FreeLensRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const FreeLensArgs&);

}  // namespace mrd
