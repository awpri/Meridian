// mrd_core: two-layer blend engine (mrd/blend.h). Device mirror:
// core/kernels/mrd_blend_device.h — same statements, same order.
#include "mrd/blend.h"

namespace mrd {
namespace {

inline float BlMin(float a, float b) { return a < b ? a : b; }
inline float BlMax(float a, float b) { return a > b ? a : b; }

inline float BlDodge(float cb, float cs) {
    if (cb <= 0.f) return 0.f;
    if (cs >= 1.f) return 1.f;
    return BlMin(1.f, cb / (1.f - cs));
}

inline float BlBurn(float cb, float cs) {
    if (cb >= 1.f) return 1.f;
    if (cs <= 0.f) return 0.f;
    return 1.f - BlMin(1.f, (1.f - cb) / cs);
}

// Separable blend B(cb, cs) for one channel.
inline float BlChannel(int m, float cb, float cs) {
    switch (m) {
        case kBlAdd: return cb + cs;
        case kBlSubtract: return BlMax(cb - cs, 0.f);
        case kBlMultiply: return cb * cs;
        case kBlScreen: return cb + cs - cb * cs;
        case kBlOverlay: return cb <= 0.5f ? 2.f * cb * cs : 1.f - 2.f * (1.f - cb) * (1.f - cs);
        case kBlSoftLight: {
            if (cs <= 0.5f) return cb - (1.f - 2.f * cs) * cb * (1.f - cb);
            const float d = cb <= 0.25f ? ((16.f * cb - 12.f) * cb + 4.f) * cb : std::sqrt(BlMax(cb, 0.f));
            return cb + (2.f * cs - 1.f) * (d - cb);
        }
        case kBlHardLight: return cs <= 0.5f ? 2.f * cs * cb : 1.f - 2.f * (1.f - cs) * (1.f - cb);
        case kBlColorDodge: return BlDodge(cb, cs);
        case kBlColorBurn: return BlBurn(cb, cs);
        case kBlLinearBurn: return BlMax(cb + cs - 1.f, 0.f);
        case kBlVividLight: return cs <= 0.5f ? BlBurn(cb, 2.f * cs) : BlDodge(cb, 2.f * cs - 1.f);
        case kBlLinearLight: return BlMin(BlMax(cb + 2.f * cs - 1.f, 0.f), 1.f);
        case kBlPinLight: return cs <= 0.5f ? BlMin(cb, 2.f * cs) : BlMax(cb, 2.f * cs - 1.f);
        case kBlHardMix: return cb + cs >= 1.f ? 1.f : 0.f;
        case kBlDifference: return cb > cs ? cb - cs : cs - cb;
        case kBlExclusion: return cb + cs - 2.f * cb * cs;
        case kBlDarken: return BlMin(cb, cs);
        case kBlLighten: return BlMax(cb, cs);
        case kBlDivide: return cb / BlMax(cs, 1e-4f);
        case kBlAverage: return 0.5f * (cb + cs);
        default: return cs;  // normal
    }
}

inline float BlLum(float r, float g, float b) { return 0.3f * r + 0.59f * g + 0.11f * b; }

// W3C SetLum + ClipColor.
inline void BlSetLum(float r, float g, float b, float l, float* o) {
    const float d = l - BlLum(r, g, b);
    r += d;
    g += d;
    b += d;
    const float L = BlLum(r, g, b);
    const float n = BlMin(r, BlMin(g, b)), x = BlMax(r, BlMax(g, b));
    if (n < 0.f) {
        const float s = L / BlMax(L - n, 1e-12f);
        r = L + (r - L) * s;
        g = L + (g - L) * s;
        b = L + (b - L) * s;
    }
    if (x > 1.f) {
        const float s = (1.f - L) / BlMax(x - L, 1e-12f);
        r = L + (r - L) * s;
        g = L + (g - L) * s;
        b = L + (b - L) * s;
    }
    o[0] = r;
    o[1] = g;
    o[2] = b;
}

inline float BlSat(float r, float g, float b) { return BlMax(r, BlMax(g, b)) - BlMin(r, BlMin(g, b)); }

// W3C SetSat: min -> 0, max -> s, mid scaled between.
inline void BlSetSat(float r, float g, float b, float s, float* o) {
    const float mx = BlMax(r, BlMax(g, b)), mn = BlMin(r, BlMin(g, b));
    if (mx > mn) {
        const float k = s / (mx - mn);
        o[0] = (r - mn) * k;
        o[1] = (g - mn) * k;
        o[2] = (b - mn) * k;
    } else {
        o[0] = 0.f;
        o[1] = 0.f;
        o[2] = 0.f;
    }
}

// B(Cb, Cs) for all three channels.
inline void BlBlend(int m, const float* cb, const float* cs, float* o) {
    float t[3];
    switch (m) {
        case kBlDarkerColor: {
            const bool s = BlLum(cs[0], cs[1], cs[2]) < BlLum(cb[0], cb[1], cb[2]);
            for (int i = 0; i < 3; ++i) o[i] = s ? cs[i] : cb[i];
            return;
        }
        case kBlLighterColor: {
            const bool s = BlLum(cs[0], cs[1], cs[2]) > BlLum(cb[0], cb[1], cb[2]);
            for (int i = 0; i < 3; ++i) o[i] = s ? cs[i] : cb[i];
            return;
        }
        case kBlHue:
            BlSetSat(cs[0], cs[1], cs[2], BlSat(cb[0], cb[1], cb[2]), t);
            BlSetLum(t[0], t[1], t[2], BlLum(cb[0], cb[1], cb[2]), o);
            return;
        case kBlSaturation:
            BlSetSat(cb[0], cb[1], cb[2], BlSat(cs[0], cs[1], cs[2]), t);
            BlSetLum(t[0], t[1], t[2], BlLum(cb[0], cb[1], cb[2]), o);
            return;
        case kBlColor:
            BlSetLum(cs[0], cs[1], cs[2], BlLum(cb[0], cb[1], cb[2]), o);
            return;
        case kBlLuminosity:
            BlSetLum(cb[0], cb[1], cb[2], BlLum(cs[0], cs[1], cs[2]), o);
            return;
        default:
            for (int i = 0; i < 3; ++i) o[i] = BlChannel(m, cb[i], cs[i]);
    }
}

// Darks/lights remap + saturation for input i (0 A, 1 B).
inline void BlAdjust(const BlendArgs& a, int i, float* c) {
    for (int j = 0; j < 3; ++j) c[j] = a.darks[i][j] + c[j] * (a.lights[i][j] - a.darks[i][j]);
    const float l = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    for (int j = 0; j < 3; ++j) c[j] = l + (c[j] - l) * a.sat[i];
}

}  // namespace

F4 BlendPixel(const F4& pa, const F4& pb0, const BlendArgs& a) {
    F4 pb = pb0;
    if (a.use_const) pb = F4{a.k[0], a.k[1], a.k[2], 1.f};
    float ca[3] = {pa.r, pa.g, pa.b}, cb[3] = {pb.r, pb.g, pb.b};
    if (a.adjust) {
        BlAdjust(a, 0, ca);
        BlAdjust(a, 1, cb);
    }
    float o[3];
    if (a.kind == 2) {
        BlBlend(a.mode, ca, cb, o);
        const float w = a.opacity * pb.a;
        return F4{ca[0] + (o[0] - ca[0]) * w, ca[1] + (o[1] - ca[1]) * w, ca[2] + (o[2] - ca[2]) * w, pa.a};
    }
    // Composite: s = top, d = bottom.
    const float* cs = a.swap ? ca : cb;
    const float* cd = a.swap ? cb : ca;
    const float as = (a.swap ? pa.a : pb.a) * a.opacity, ad = a.swap ? pb.a : pa.a;
    BlBlend(a.mode, cd, cs, o);
    const float ao = as + ad * (1.f - as);
    const float inv = ao > 1e-9f ? 1.f / ao : 0.f;
    const float w1 = as * (1.f - ad), w2 = as * ad, w3 = (1.f - as) * ad;
    return F4{(w1 * cs[0] + w2 * o[0] + w3 * cd[0]) * inv, (w1 * cs[1] + w2 * o[1] + w3 * cd[1]) * inv,
              (w1 * cs[2] + w2 * o[2] + w3 * cd[2]) * inv, ao};
}

template <class P>
void BlendRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst, const BlendArgs& args) {
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const int ax = x + args.origin_x, ay = y + args.origin_y;
            const int bx = x + args.origin2_x, by = y + args.origin2_y;
            const F4 pa = (ax >= 0 && ay >= 0 && ax < a.w && ay < a.h) ? Traits<P>::load(a.at(ax, ay)) : F4{};
            const F4 pb = (b.w > 0 && bx >= 0 && by >= 0 && bx < b.w && by < b.h) ? Traits<P>::load(b.at(bx, by)) : F4{};
            dst.at(x, y) = Traits<P>::store(BlendPixel(pa, pb, args));
        }
}

template void BlendRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const BlendArgs&);
template void BlendRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&, const BlendArgs&);
template void BlendRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const BlendArgs&);

}  // namespace mrd
