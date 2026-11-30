// mrd_core: the zap-fan engine (see mrd/zapfan.h). Device mirror:
// core/kernels/mrd_zapfan_device.h — same statements, same order.
#include "mrd/zapfan.h"

#include <cmath>

#include "mrd/noise.h"
#include "mrd/zap.h"

namespace mrd {

template <class P>
float ZapFanValue(const ConstView<P>& obj, const ZapFanArgs& a, int ox0, int oy0, int lx, int ly) {
    const int b = a.blur < 0 ? 0 : (a.blur > kZapFanMaxBlur ? kZapFanMaxBlur : a.blur);
    float s = 0.f;
    for (int dy = -b; dy <= b; ++dy)
        for (int dx = -b; dx <= b; ++dx) {
            const int tx = lx + dx - ox0, ty = ly + dy - oy0;
            if (obj.w <= 0 || tx < 0 || ty < 0 || tx >= obj.w || ty >= obj.h) continue;
            const F4 c = Traits<P>::load(obj.at(tx, ty));
            s += a.use_luma != 0 ? (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) * c.a : c.a;
        }
    return s / (float)((2 * b + 1) * (2 * b + 1));
}

template <class P>
void ZapFanEdge(const ConstView<P>& obj, const ZapFanArgs& a, int ox0, int oy0, int lx, int ly, float* dx,
                float* dy) {
    const int h = (a.blur < 0 ? 0 : (a.blur > kZapFanMaxBlur ? kZapFanMaxBlur : a.blur)) + 1;
    *dx = ZapFanValue(obj, a, ox0, oy0, lx + h, ly) - ZapFanValue(obj, a, ox0, oy0, lx - h, ly);
    *dy = ZapFanValue(obj, a, ox0, oy0, lx, ly + h) - ZapFanValue(obj, a, ox0, oy0, lx, ly - h);
}

template <class P>
void ZapFanPoint(const ConstView<P>& obj, const ZapFanArgs& a, int ox0, int oy0, int k, float* x, float* y,
                 float* nx, float* ny) {
    float best = -1.f, bx = kZapFanOff, by = 0.f, bnx = 0.f, bny = 0.f;
    for (int j = 0; j < a.gy; ++j) {
        const int ly = ZapFanGridPos(j, a.gy, a.lh);
        for (int i = 0; i < a.gx; ++i) {
            const int lx = ZapFanGridPos(i, a.gx, a.lw);
            float ex = 0.f, ey = 0.f;
            ZapFanEdge(obj, a, ox0, oy0, lx, ly, &ex, &ey);
            const float m = std::sqrt(ex * ex + ey * ey);
            if (m < a.thr || m <= 1e-6f) continue;
            const float sc = Hash01((uint32_t)k, (uint32_t)(j * a.gx + i), a.salt);
            if (sc > best) {
                best = sc;
                bx = (float)lx + 0.5f;
                by = (float)ly + 0.5f;
                bnx = -ex / m;
                bny = -ey / m;
            }
        }
    }
    *x = bx;
    *y = by;
    *nx = bnx;
    *ny = bny;
}

template <class P>
void ZapFanRender(const ConstView<P>& src, const ConstView<P>& obj, const View<P>& dst, const ZapFanArgs& a) {
    const int ox0 = (int)a.layer_x0 - a.origin2_x, oy0 = (int)a.layer_y0 - a.origin2_y;
    const int n = a.n < 1 ? 1 : (a.n > kZapFanMax ? kZapFanMax : a.n);
    float ex[kZapFanMax], ey[kZapFanMax], enx[kZapFanMax], eny[kZapFanMax];
    for (int k = 0; k < n; ++k) ZapFanPoint(obj, a, ox0, oy0, k, &ex[k], &ey[k], &enx[k], &eny[k]);
    const float wc = a.wc > 1e-3f ? a.wc : 1e-3f, wg = a.wg > 1e-3f ? a.wg : 1e-3f;
    const float reach = a.amp * 1.1f + 8.f * wg + 4.f * wc + 2.f;
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const int sx = x + a.origin_x, sy = y + a.origin_y;
            const F4 S = sx >= 0 && sy >= 0 && sx < src.w && sy < src.h ? Traits<P>::load(src.at(sx, sy)) : F4{};
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            if (a.show == 2) {
                float dx = 0.f, dy = 0.f;
                ZapFanEdge(obj, a, ox0, oy0, (int)a.layer_x0 + x, (int)a.layer_y0 + y, &dx, &dy);
                const float m = std::sqrt(dx * dx + dy * dy);
                const float v = m >= a.thr && m > 1e-6f ? 1.f : 0.5f * (m < 1.f ? m : 1.f);
                dst.at(x, y) = Traits<P>::store(F4{v, v, v, 1.f});
                continue;
            }
            float gs = 0.f, cs = 0.f;
            for (int k = 0; k < n; ++k) {
                if (ex[k] >= 1e28f) continue;
                const uint32_t uk = (uint32_t)k;
                const uint32_t sb = a.salt + uk * 0x9E3779B9u;
                const float k0 = Hash01(uk, 3u, a.salt) * 97.f;
                const float br = 0.7f + 0.3f * Hash01(uk, 4u, a.salt);
                float ax, ay, bx, by;
                int pin;
                if (a.mode == 2) {
                    const float t = (2.f * Hash01(uk, 5u, a.salt) - 1.f) * a.spread;
                    const float ct = std::cos(t), st = std::sin(t);
                    const float dxn = enx[k] * ct - eny[k] * st, dyn = enx[k] * st + eny[k] * ct;
                    const float L = a.len * (0.5f + 0.5f * Hash01(uk, 6u, a.salt));
                    ax = ex[k];
                    ay = ey[k];
                    bx = ax + dxn * L;
                    by = ay + dyn * L;
                    pin = 1;
                } else {
                    ax = a.px;
                    ay = a.py;
                    bx = ex[k];
                    by = ey[k];
                    pin = 0;
                }
                const float vx = bx - ax, vy = by - ay;
                const float L = std::sqrt(vx * vx + vy * vy);
                if (L <= 1e-3f) continue;
                const ZD z = ZapSeg(lx, ly, ax, ay, vx / L, vy / L, L, 0.f, L, a.amp, a.cell, k0, a.tau, sb, a.oct,
                                    a.gain, pin, reach);
                if (z.d >= 1e29f) continue;
                const float fade = pin == 1 ? 1.f - 0.6f * z.g : 1.f;
                gs += std::exp(-z.d / wg) * br * fade;
                cs += std::exp(-z.d * z.d / (2.f * wc * wc)) * br * fade;
            }
            dst.at(x, y) = Traits<P>::store(ZapLightOver(S, gs * a.gi * a.col[0] + cs * a.ci,
                                                         gs * a.gi * a.col[1] + cs * a.ci,
                                                         gs * a.gi * a.col[2] + cs * a.ci, a.only != 0));
        }
}

template float ZapFanValue<PxF>(const ConstView<PxF>&, const ZapFanArgs&, int, int, int, int);
template void ZapFanPoint<PxF>(const ConstView<PxF>&, const ZapFanArgs&, int, int, int, float*, float*, float*,
                               float*);
template void ZapFanRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const ZapFanArgs&);
template void ZapFanRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&,
                                 const ZapFanArgs&);
template void ZapFanRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const ZapFanArgs&);

}  // namespace mrd
