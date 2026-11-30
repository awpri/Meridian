// mrd_core: the multi-stop gradient render engine (see mrd/gradstops_render.h).
// Device mirror: core/kernels/mrd_gradstops_device.h — same statements, same order.
#include "mrd/gradstops_render.h"

#include <cmath>

#include "mrd/noise.h"

namespace mrd {

float GradStopsParam(const GradStopsArgs& a, float lx, float ly) {
    const float ex = a.ex - a.sx, ey = a.ey - a.sy;
    const float el2 = ex * ex + ey * ey > 1e-6f ? ex * ex + ey * ey : 1e-6f;
    const float el = std::sqrt(el2);
    const float dx = lx - a.sx, dy = ly - a.sy;
    float t;
    if (a.shape == 2) {
        t = std::sqrt(dx * dx + dy * dy) / el;
    } else if (a.shape == 3) {
        // atan2(0, 0) is undefined territory: a pixel centre exactly on the start point
        // (or a zero-length axis) is pinned to angle 0 so the CPU and every device agree.
        const float ang = (dx == 0.f && dy == 0.f) ? 0.f : std::atan2(dy, dx);
        const float ang0 = (ex == 0.f && ey == 0.f) ? 0.f : std::atan2(ey, ex);
        t = (ang - ang0) * 0.15915494309189535f;
        t = t - std::floor(t);
    } else if (a.shape == 4) {
        t = std::fabs((dx * ex + dy * ey) / el2);
    } else if (a.shape == 5) {
        const float u = (dx * ex + dy * ey) / el2, v = (dx * -ey + dy * ex) / el2;
        t = std::fabs(u) + std::fabs(v);
    } else {
        t = (dx * ex + dy * ey) / el2;
    }
    if (a.repeat == 1) {
        t = t - std::floor(t);
    } else if (a.repeat == 2) {
        const float m = t - 2.f * std::floor(t * 0.5f);
        t = m > 1.f ? 2.f - m : m;
    }
    return t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
}

template <class P>
void GradStopsRender(const ConstView<P>& src, const View<P>& dst, const GradStopsArgs& a) {
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const int sx = x + a.origin_x, sy = y + a.origin_y;
            const F4 S = sx >= 0 && sy >= 0 && sx < src.w && sy < src.h ? Traits<P>::load(src.at(sx, sy)) : F4{};
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const float t = GradStopsParam(a, lx, ly);
            float c[4];
            GradPremul(a.stops, t, a.smooth != 0, c);
            const float pa = c[3];
            float cr = pa > 1e-6f ? c[0] / pa : 0.f;
            float cg = pa > 1e-6f ? c[1] / pa : 0.f;
            float cb = pa > 1e-6f ? c[2] / pa : 0.f;
            if (a.dither > 0.f) {
                const float dn = (Hash01((uint32_t)(int32_t)std::floor(lx), (uint32_t)(int32_t)std::floor(ly), 0x2545F491u) - 0.5f) * a.dither;
                cr += dn;
                cg += dn;
                cb += dn;
            }
            const float ga = pa * a.opacity;
            const float oa = ga + S.a * (1.f - ga);
            const float k = S.a * (1.f - ga);
            F4 o;
            if (oa > 1e-6f) {
                const float inv = 1.f / oa;
                o.r = (cr * ga + S.r * k) * inv;
                o.g = (cg * ga + S.g * k) * inv;
                o.b = (cb * ga + S.b * k) * inv;
            }
            o.a = oa;
            dst.at(x, y) = Traits<P>::store(o);
        }
}

template void GradStopsRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const GradStopsArgs&);
template void GradStopsRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const GradStopsArgs&);
template void GradStopsRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const GradStopsArgs&);

}  // namespace mrd
