// mrd_core: spatial infill (see mrd/infill.h). Device mirror:
// core/kernels/mrd_infill_device.h — same statements, same order.
#include "mrd/infill.h"

#include <cmath>
#include <vector>

namespace mrd {
namespace {

template <class P>
inline F4 ITap(const ConstView<P>& v, int x, int y) {
    if (v.w <= 0 || x < 0 || y < 0 || x >= v.w || y >= v.h) return F4{};
    return Traits<P>::load(v.at(x, y));
}

inline float ISmooth(float e0, float e1, float x) {
    if (e1 <= e0) return x < e0 ? 0.f : 1.f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

}  // namespace

template <class P>
float InfillWeight(const ConstView<P>& src, const ConstView<P>& matte, const InfillArgs& a, int sx0, int sy0,
                   int mx0, int my0, int lx, int ly) {
    if (a.fill_alpha != 0) return ITap(src, lx - sx0, ly - sy0).a;
    if (matte.w <= 0) return 1.f;
    const int e = a.expand < 0 ? 0 : (a.expand > kInfillMaxExpand ? kInfillMaxExpand : a.expand);
    float hole = 0.f;
    for (int dy = -e; dy <= e; ++dy)
        for (int dx = -e; dx <= e; ++dx) {
            const F4 m = ITap(matte, lx + dx - mx0, ly + dy - my0);
            float v = a.use_alpha != 0 ? m.a : (0.2126f * m.r + 0.7152f * m.g + 0.0722f * m.b) * m.a;
            if (a.invert != 0) v = 1.f - v;
            const float h = ISmooth(a.thr - a.soft, a.thr + a.soft, v);
            hole = h > hole ? h : hole;
        }
    return 1.f - hole;
}

template <class P>
void InfillRender(const ConstView<P>& src, const ConstView<P>& matte, const View<P>& dst, const InfillArgs& a) {
    const int sx0 = (int)a.layer_x0 - a.origin_x, sy0 = (int)a.layer_y0 - a.origin_y;
    const int mx0 = (int)a.layer_x0 - a.origin2_x, my0 = (int)a.layer_y0 - a.origin2_y;
    int lw[kInfillMaxLevels], lh[kInfillMaxLevels];
    const int n = InfillLevels(a.lw, a.lh, lw, lh);
    std::vector<std::vector<F4>> C((size_t)n), F((size_t)n);
    std::vector<std::vector<float>> W((size_t)n);
    // Level 0 (MrdInfillInit).
    C[0].resize((size_t)lw[0] * lh[0]);
    W[0].resize((size_t)lw[0] * lh[0]);
    for (int y = 0; y < lh[0]; ++y)
        for (int x = 0; x < lw[0]; ++x) {
            const float w = InfillWeight(src, matte, a, sx0, sy0, mx0, my0, x, y);
            const F4 s = ITap(src, x - sx0, y - sy0);
            const float k = a.fill_alpha != 0 ? 1.f : w;
            C[0][(size_t)y * lw[0] + x] = F4{s.r * s.a * k, s.g * s.a * k, s.b * s.a * k, s.a * k};
            W[0][(size_t)y * lw[0] + x] = w;
        }
    // Push (MrdInfillDown).
    for (int L = 1; L < n; ++L) {
        C[L].resize((size_t)lw[L] * lh[L]);
        W[L].resize((size_t)lw[L] * lh[L]);
        for (int y = 0; y < lh[L]; ++y)
            for (int x = 0; x < lw[L]; ++x) {
                float r = 0.f, g = 0.f, b = 0.f, al = 0.f, w = 0.f, cnt = 0.f;
                for (int j = 0; j < 2; ++j)
                    for (int i = 0; i < 2; ++i) {
                        const int cx = 2 * x + i, cy = 2 * y + j;
                        if (cx >= lw[L - 1] || cy >= lh[L - 1]) continue;
                        const F4& c = C[L - 1][(size_t)cy * lw[L - 1] + cx];
                        r += c.r;
                        g += c.g;
                        b += c.b;
                        al += c.a;
                        w += W[L - 1][(size_t)cy * lw[L - 1] + cx];
                        cnt += 1.f;
                    }
                const float inv = 1.f / cnt;
                C[L][(size_t)y * lw[L] + x] = F4{r * inv, g * inv, b * inv, al * inv};
                W[L][(size_t)y * lw[L] + x] = w * inv;
            }
    }
    // Pull: the top (MrdInfillTop), then each level (MrdInfillUp).
    const int T = n - 1;
    F[T].resize((size_t)lw[T] * lh[T]);
    for (size_t i = 0; i < F[T].size(); ++i) {
        const float w = W[T][i];
        const F4& c = C[T][i];
        F[T][i] = w > 1e-6f ? F4{c.r / w, c.g / w, c.b / w, c.a / w} : F4{};
    }
    auto pull = [&](int L, int x, int y) {
        // Bilinear F_{L+1} at the parent position of child pixel (x, y).
        const int pw = lw[L + 1], ph = lh[L + 1];
        const float fx = ((float)x + 0.5f) * 0.5f - 0.5f, fy = ((float)y + 0.5f) * 0.5f - 0.5f;
        const float x0f = std::floor(fx), y0f = std::floor(fy);
        const float tx = fx - x0f, ty = fy - y0f;
        int x0 = (int)x0f, y0 = (int)y0f, x1 = x0 + 1, y1 = y0 + 1;
        x0 = x0 < 0 ? 0 : (x0 > pw - 1 ? pw - 1 : x0);
        x1 = x1 < 0 ? 0 : (x1 > pw - 1 ? pw - 1 : x1);
        y0 = y0 < 0 ? 0 : (y0 > ph - 1 ? ph - 1 : y0);
        y1 = y1 < 0 ? 0 : (y1 > ph - 1 ? ph - 1 : y1);
        const F4& a00 = F[L + 1][(size_t)y0 * pw + x0];
        const F4& a10 = F[L + 1][(size_t)y0 * pw + x1];
        const F4& a01 = F[L + 1][(size_t)y1 * pw + x0];
        const F4& a11 = F[L + 1][(size_t)y1 * pw + x1];
        const float w00 = (1.f - tx) * (1.f - ty), w10 = tx * (1.f - ty), w01 = (1.f - tx) * ty, w11 = tx * ty;
        const F4 up{a00.r * w00 + a10.r * w10 + a01.r * w01 + a11.r * w11,
                    a00.g * w00 + a10.g * w10 + a01.g * w01 + a11.g * w11,
                    a00.b * w00 + a10.b * w10 + a01.b * w01 + a11.b * w11,
                    a00.a * w00 + a10.a * w10 + a01.a * w01 + a11.a * w11};
        const F4& c = C[L][(size_t)y * lw[L] + x];
        const float k = 1.f - W[L][(size_t)y * lw[L] + x];
        return F4{c.r + k * up.r, c.g + k * up.g, c.b + k * up.b, c.a + k * up.a};
    };
    for (int L = T - 1; L >= 1; --L) {
        F[L].resize((size_t)lw[L] * lh[L]);
        for (int y = 0; y < lh[L]; ++y)
            for (int x = 0; x < lw[L]; ++x) F[L][(size_t)y * lw[L] + x] = pull(L, x, y);
    }
    // Level 0 straight into dst.
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const int lx = (int)a.layer_x0 + x, ly = (int)a.layer_y0 + y;
            F4 o{};
            if (lx >= 0 && ly >= 0 && lx < lw[0] && ly < lh[0]) {
                if (a.show == 2) {
                    const float h = 1.f - W[0][(size_t)ly * lw[0] + lx];
                    o = F4{h, h, h, 1.f};
                } else {
                    const F4 p = pull(0, lx, ly);
                    const float inv = p.a > 1e-6f ? 1.f / p.a : 0.f;
                    o = F4{p.r * inv, p.g * inv, p.b * inv, p.a};
                }
            }
            dst.at(x, y) = Traits<P>::store(o);
        }
}

template float InfillWeight<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const InfillArgs&, int, int, int, int,
                                 int, int);
template void InfillRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const InfillArgs&);
template void InfillRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&,
                                 const InfillArgs&);
template void InfillRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const InfillArgs&);

}  // namespace mrd
