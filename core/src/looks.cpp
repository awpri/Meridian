// mrd_core: the look engine (mrd/looks.h). Device mirror:
// core/kernels/mrd_looks_device.h — same statements, same order.
#include "mrd/looks.h"

#include <cmath>

#include "mrd_looks_table.h"

namespace mrd {
namespace {

constexpr float kLookTable[MRD_LOOK_COUNT * MRD_LOOK_PARAMS] = {MRD_LOOK_TABLE};

inline float LkClamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

inline float LkSmooth(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

// W3C soft light of source s over backdrop b (both in [0, 1]).
inline float LkSoft(float b, float s) {
    if (s <= 0.5f) return b - (1.f - 2.f * s) * b * (1.f - b);
    const float d = b <= 0.25f ? ((16.f * b - 12.f) * b + 4.f) * b : std::sqrt(b);
    return b + (2.f * s - 1.f) * (d - b);
}

// Contrast S-curve about mid grey (x in [0, 1]).
inline float LkS(float x, float c) { return x + c * (x * x * (3.f - 2.f * x) - x); }

}  // namespace

void LookApply(int look, float* pr, float* pg, float* pb) {
    if (look < 1 || look > MRD_LOOK_COUNT) return;
    const float* q = &kLookTable[(look - 1) * MRD_LOOK_PARAMS];
    float r = *pr, g = *pg, b = *pb;
    const float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    r = y * q[0] + r * (1.f - q[0]);  // exact grey at mono 1
    g = y * q[0] + g * (1.f - q[0]);
    b = y * q[0] + b * (1.f - q[0]);
    r = y + (r - y) * q[1];
    g = y + (g - y) * q[1];
    b = y + (b - y) * q[1];
    if (q[16] > 0.f) {
        const float t = LkSmooth(q[17] - 0.35f, q[17] + 0.35f, y);
        const float tr = q[10] + (q[13] - q[10]) * t;
        const float tg = q[11] + (q[14] - q[11]) * t;
        const float tb = q[12] + (q[15] - q[12]) * t;
        r = r + (LkSoft(LkClamp01(r), tr) - r) * q[16];
        g = g + (LkSoft(LkClamp01(g), tg) - g) * q[16];
        b = b + (LkSoft(LkClamp01(b), tb) - b) * q[16];
    }
    r = q[5] + r * (q[2] - q[5]);
    g = q[6] + g * (q[3] - q[6]);
    b = q[7] + b * (q[4] - q[7]);
    const float ig = 1.f / q[8];
    r = std::pow(r > 0.f ? r : 0.f, ig);
    g = std::pow(g > 0.f ? g : 0.f, ig);
    b = std::pow(b > 0.f ? b : 0.f, ig);
    *pr = LkS(LkClamp01(r), q[9]);
    *pg = LkS(LkClamp01(g), q[9]);
    *pb = LkS(LkClamp01(b), q[9]);
}

F4 LookPixel(const LookArgs& a, F4 c) {
    float vr = c.r, vg = c.g, vb = c.b;
    if (a.convert != 0) {
        const float lr = CsDecode(a.host_tf, c.r), lg = CsDecode(a.host_tf, c.g), lb = CsDecode(a.host_tf, c.b);
        const float* m = a.to_lut;
        vr = CsEncode(a.lut_tf, m[0] * lr + m[1] * lg + m[2] * lb);
        vg = CsEncode(a.lut_tf, m[3] * lr + m[4] * lg + m[5] * lb);
        vb = CsEncode(a.lut_tf, m[6] * lr + m[7] * lg + m[8] * lb);
    }
    for (int k = 0; k < kLookSlots; ++k) {
        if (a.look[k] == 0) continue;
        float wr = LkClamp01(vr), wg = LkClamp01(vg), wb = LkClamp01(vb);
        LookApply(a.look[k], &wr, &wg, &wb);
        vr = vr + (wr - vr) * a.mix[k];
        vg = vg + (wg - vg) * a.mix[k];
        vb = vb + (wb - vb) * a.mix[k];
    }
    if (a.convert != 0) {
        const float lr = CsDecode(a.lut_tf, vr), lg = CsDecode(a.lut_tf, vg), lb = CsDecode(a.lut_tf, vb);
        const float* m = a.to_host;
        vr = CsEncode(a.host_tf, m[0] * lr + m[1] * lg + m[2] * lb);
        vg = CsEncode(a.host_tf, m[3] * lr + m[4] * lg + m[5] * lb);
        vb = CsEncode(a.host_tf, m[6] * lr + m[7] * lg + m[8] * lb);
    }
    return F4{c.r + (vr - c.r) * a.amount, c.g + (vg - c.g) * a.amount, c.b + (vb - c.b) * a.amount, c.a};
}

template <class P>
void LookRender(const ConstView<P>& src, const View<P>& dst, const LookArgs& a) {
    const bool active = a.amount != 0.f && (a.look[0] != 0 || a.look[1] != 0 || a.look[2] != 0);
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const F4 s = Traits<P>::load(src.at(x + a.origin_x, y + a.origin_y));
            dst.at(x, y) = Traits<P>::store(active ? LookPixel(a, s) : s);
        }
}

template void LookRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const LookArgs&);
template void LookRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const LookArgs&);
template void LookRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const LookArgs&);

}  // namespace mrd
