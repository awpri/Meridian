// mrd_core: the color-op engine (mrd/colorops.h). The device mirror is
// core/kernels/mrd_colorops_device.h — written statement-for-statement with
// the same scalar locals; change both together.
#include "mrd/colorops.h"

namespace mrd {
namespace {

constexpr float kCb = 1.8556f;  // 2 * (1 - 0.0722)
constexpr float kCr = 1.5748f;  // 2 * (1 - 0.2126)
constexpr float kTwoPi = 6.28318530717958647692f;

}  // namespace

F4 ColorOp(const ColorOpArgs& a, F4 c, float lx, float ly) {
    const float* p = a.p;
    float r = c.r, g = c.g, b = c.b, al = c.a;
    const float y = OpLuma(r, g, b);
    switch (a.op) {
        case kOpGamma: {
            r = OpSignedPow(r, p[0]);
            g = OpSignedPow(g, p[1]);
            b = OpSignedPow(b, p[2]);
            break;
        }
        case kOpInvert: {
            float orr = r, og = g, ob = b, oa = al;
            const int m = a.i[0];
            if (m == 1 || m == 8) {
                orr = 1.f - r;
                og = 1.f - g;
                ob = 1.f - b;
            } else if (m == 2) {
                orr = 1.f - r;
            } else if (m == 3) {
                og = 1.f - g;
            } else if (m == 4) {
                ob = 1.f - b;
            } else if (m == 6) {
                const float d = 1.f - 2.f * y;  // luma -> 1 - luma, chroma kept
                orr = r + d;
                og = g + d;
                ob = b + d;
            } else if (m == 7) {  // chroma negated, luma kept
                orr = 2.f * y - r;
                og = 2.f * y - g;
                ob = 2.f * y - b;
            }
            if (m == 5 || m == 8) oa = 1.f - al;
            r = r + (orr - r) * p[0];
            g = g + (og - g) * p[0];
            b = b + (ob - b) * p[0];
            al = al + (oa - al) * p[0];
            break;
        }
        case kOpChromaClamp: {
            float cb = (b - y) / kCb * p[0];
            float cr = (r - y) / kCr * p[0];
            const float m2 = cb * cb + cr * cr;
            if (m2 > p[1] * p[1]) {
                const float s = p[1] / std::sqrt(m2);
                cb = cb * s;
                cr = cr * s;
            }
            float yy = y * p[2];
            if (a.i[0]) yy = yy < p[3] ? p[3] : (yy > p[4] ? p[4] : yy);
            r = yy + kCr * cr;
            b = yy + kCb * cb;
            g = (yy - 0.2126f * r - 0.0722f * b) / 0.7152f;
            break;
        }
        case kOpTint: {
            const float t = OpClamp01(y);
            float tr = p[0] + (p[3] - p[0]) * t;
            float tg = p[1] + (p[4] - p[1]) * t;
            float tb = p[2] + (p[5] - p[2]) * t;
            if (a.i[0]) {  // keep the pixel's brightness, take the tint's color
                const float d = y - OpLuma(tr, tg, tb);
                tr = tr + d;
                tg = tg + d;
                tb = tb + d;
            }
            r = r + (tr - r) * p[6];
            g = g + (tg - g) * p[6];
            b = b + (tb - b) * p[6];
            break;
        }
        case kOpChannelShuffle: {
            const F4 s{r, g, b, al};
            r = OpShuffleSource(a.i[0], s, y) * p[0] + p[4];
            g = OpShuffleSource(a.i[1], s, y) * p[1] + p[5];
            b = OpShuffleSource(a.i[2], s, y) * p[2] + p[6];
            al = OpShuffleSource(a.i[3], s, y) * p[3] + p[7];
            break;
        }
        case kOpMatrix: {
            const float mr = p[0] * r + p[1] * g + p[2] * b + p[3];
            const float mg = p[4] * r + p[5] * g + p[6] * b + p[7];
            const float mb = p[8] * r + p[9] * g + p[10] * b + p[11];
            r = r + (mr - r) * p[12];
            g = g + (mg - g) * p[12];
            b = b + (mb - b) * p[12];
            break;
        }
        case kOpPosterize: {
            const float s = p[0] - 1.f;
            float d = 0.f;
            if (p[1] > 0.f) {
                const uint32_t ix = (uint32_t)(int32_t)std::floor(lx * a.inv_dsx);
                const uint32_t iy = (uint32_t)(int32_t)std::floor(ly * a.inv_dsy);
                d = (Hash01(ix, iy, a.salt) - 0.5f) * p[1];
            }
            if (a.i[0] == 2) {  // quantize luma only, keep chroma
                const float q = std::floor(y * s + 0.5f + d) / s;
                const float dy = q - y;
                r = r + dy;
                g = g + dy;
                b = b + dy;
            } else {
                r = std::floor(r * s + 0.5f + d) / s;
                g = std::floor(g * s + 0.5f + d) / s;
                b = std::floor(b * s + 0.5f + d) / s;
            }
            break;
        }
        case kOpSolarize: {
            const float lo = p[0] - p[1], hi = p[0] + p[1];
            if (a.i[0] == 2) {
                const float m = OpSmooth(lo, hi, y);
                r = r + (1.f - 2.f * r) * m;
                g = g + (1.f - 2.f * g) * m;
                b = b + (1.f - 2.f * b) * m;
            } else {
                r = r + (1.f - 2.f * r) * OpSmooth(lo, hi, r);
                g = g + (1.f - 2.f * g) * OpSmooth(lo, hi, g);
                b = b + (1.f - 2.f * b) * OpSmooth(lo, hi, b);
            }
            break;
        }
        case kOpPseudoColor: {
            float hr, hg, hb;
            OpHue(y * p[0] + p[1], &hr, &hg, &hb);
            const float v = a.i[0] ? OpClamp01(y) : 1.f;
            const float pr = v * (1.f + (hr - 1.f) * p[2]);
            const float pg = v * (1.f + (hg - 1.f) * p[2]);
            const float pb = v * (1.f + (hb - 1.f) * p[2]);
            r = r + (pr - r) * p[3];
            g = g + (pg - g) * p[3];
            b = b + (pb - b) * p[3];
            break;
        }
        case kOpDuotone: {
            float t = OpClamp01(y);
            if (p[7] != 1.f) t = OpSignedPow(t, p[7]);
            const float dr = p[0] + (p[3] - p[0]) * t;
            const float dg = p[1] + (p[4] - p[1]) * t;
            const float db = p[2] + (p[5] - p[2]) * t;
            r = r + (dr - r) * p[6];
            g = g + (dg - g) * p[6];
            b = b + (db - b) * p[6];
            break;
        }
        case kOpTritone: {
            const float t = OpClamp01(y);
            float dr, dg, db;
            if (t < p[9]) {
                const float u = t / p[9];
                dr = p[0] + (p[3] - p[0]) * u;
                dg = p[1] + (p[4] - p[1]) * u;
                db = p[2] + (p[5] - p[2]) * u;
            } else {
                const float u = (t - p[9]) / (1.f - p[9]);
                dr = p[3] + (p[6] - p[3]) * u;
                dg = p[4] + (p[7] - p[4]) * u;
                db = p[5] + (p[8] - p[5]) * u;
            }
            r = r + (dr - r) * p[10];
            g = g + (dg - g) * p[10];
            b = b + (db - b) * p[10];
            break;
        }
        case kOpQuadtone: {
            const float t = OpClamp01(y) * 3.f;
            float seg = std::floor(t);
            seg = seg > 2.f ? 2.f : seg;
            const float u = t - seg;
            const int k = (int)seg * 3;
            const float dr = p[k] + (p[k + 3] - p[k]) * u;
            const float dg = p[k + 1] + (p[k + 4] - p[k + 1]) * u;
            const float db = p[k + 2] + (p[k + 5] - p[k + 2]) * u;
            r = r + (dr - r) * p[12];
            g = g + (dg - g) * p[12];
            b = b + (db - b) * p[12];
            break;
        }
        case kOpMonochrome: {
            const float v = p[0] * r + p[1] * g + p[2] * b;
            r = r + (v * p[3] - r) * p[6];
            g = g + (v * p[4] - g) * p[6];
            b = b + (v * p[5] - b) * p[6];
            break;
        }
        case kOpGamutWarning: {
            const float cb = (b - y) / kCb;
            const float cr = (r - y) / kCr;
            const float chroma = std::sqrt(cb * cb + cr * cr);
            if (y < p[0] || y > p[1] || chroma > p[2]) {
                float on = 1.f;
                if (p[6] > 0.f) {
                    const float k = std::floor((lx + ly) / p[6]);
                    on = (k * 0.5f != std::floor(k * 0.5f)) ? 0.f : 1.f;
                }
                r = p[3] * on;
                g = p[4] * on;
                b = p[5] * on;
            } else if (a.i[0] == 2) {
                r = y;
                g = y;
                b = y;
            } else if (a.i[0] == 3) {
                al = 0.f;
            }
            break;
        }
        case kOpBleachBypass: {
            const float yc = OpClamp01(y);
            const float cr0 = OpClamp01(r), cg0 = OpClamp01(g), cb0 = OpClamp01(b);
            float orr = cr0 < 0.5f ? 2.f * cr0 * yc : 1.f - 2.f * (1.f - cr0) * (1.f - yc);
            float og = cg0 < 0.5f ? 2.f * cg0 * yc : 1.f - 2.f * (1.f - cg0) * (1.f - yc);
            float ob = cb0 < 0.5f ? 2.f * cb0 * yc : 1.f - 2.f * (1.f - cb0) * (1.f - yc);
            orr = (orr - 0.5f) * p[1] + 0.5f;
            og = (og - 0.5f) * p[1] + 0.5f;
            ob = (ob - 0.5f) * p[1] + 0.5f;
            r = r + (orr - r) * p[0];
            g = g + (og - g) * p[0];
            b = b + (ob - b) * p[0];
            break;
        }
        case kOpTwoStrip: {
            // Red and green records only; blue synthesized from the dyes.
            const float tb = g + ((r + g) * 0.5f - g) * p[1];
            b = b + (tb - b) * p[0];
            break;
        }
        case kOpThreeStrip: {
            const float s = p[1];
            const float tr = r * (1.f + s) - (g + b) * 0.5f * s;
            const float tg = g * (1.f + s) - (r + b) * 0.5f * s;
            const float tb = b * (1.f + s) - (r + g) * 0.5f * s;
            r = r + (tr - r) * p[0];
            g = g + (tg - g) * p[0];
            b = b + (tb - b) * p[0];
            break;
        }
        case kOpZebraTone: {
            float zr, zg, zb;
            if (a.i[0] == 2) {
                zr = 0.5f - 0.5f * std::cos(kTwoPi * p[0] * r + p[1]);
                zg = 0.5f - 0.5f * std::cos(kTwoPi * p[0] * g + p[1]);
                zb = 0.5f - 0.5f * std::cos(kTwoPi * p[0] * b + p[1]);
            } else {
                zr = 0.5f - 0.5f * std::cos(kTwoPi * p[0] * y + p[1]);
                zg = zr;
                zb = zr;
            }
            r = r + (zr - r) * p[2];
            g = g + (zg - g) * p[2];
            b = b + (zb - b) * p[2];
            break;
        }
        case kOpScanlines: {
            const float fx = lx * a.inv_dsx, fy = ly * a.inv_dsy;
            const float s = 0.5f + 0.5f * std::cos(kTwoPi * fy / p[0]);
            const float mask = 1.f - p[1] * (1.f - s);
            float br = r, bg = g, bb = b;
            if (a.i[0]) {
                br = y;
                bg = y;
                bb = y;
            }
            if (p[2] > 0.f) {
                const float n = (Hash01((uint32_t)(int32_t)std::floor(fx),
                                        (uint32_t)(int32_t)std::floor(fy), a.salt) - 0.5f) * p[2];
                br = br + n;
                bg = bg + n;
                bb = bb + n;
            }
            float wr = 1.f, wg = 1.f, wb = 1.f;
            if (!a.i[0] && p[3] > 0.f) {  // RGB phosphor triad columns
                const float k = std::floor(fx * 3.f / p[0]);
                const float kk = k - 3.f * std::floor(k / 3.f);
                const float hi = 1.f + p[3], lo = 1.f - 0.5f * p[3];
                wr = kk == 0.f ? hi : lo;
                wg = kk == 1.f ? hi : lo;
                wb = kk == 2.f ? hi : lo;
            }
            r = br * mask * wr;
            g = bg * mask * wg;
            b = bb * mask * wb;
            break;
        }
        case kOpLinearGradient: {
            const float dx = p[2] - p[0], dy = p[3] - p[1];
            const float len2 = dx * dx + dy * dy;
            float t = len2 > 1e-9f ? ((lx - p[0]) * dx + (ly - p[1]) * dy) / len2 : 0.f;
            t = OpClamp01(t);
            float gr = p[4] + (p[7] - p[4]) * t;
            float gg = p[5] + (p[8] - p[5]) * t;
            float gb = p[6] + (p[9] - p[6]) * t;
            if (p[10] > 0.f) {
                const float n = (Hash01((uint32_t)(int32_t)std::floor(lx * a.inv_dsx),
                                        (uint32_t)(int32_t)std::floor(ly * a.inv_dsy), a.salt) -
                                 0.5f) * p[10];
                gr = gr + n;
                gg = gg + n;
                gb = gb + n;
            }
            float orr = gr, og = gg, ob = gb, oa = al;
            const int m = a.i[0];
            if (m == 2) {
                orr = r * gr;
                og = g * gg;
                ob = b * gb;
            } else if (m == 3) {
                orr = 1.f - (1.f - r) * (1.f - gr);
                og = 1.f - (1.f - g) * (1.f - gg);
                ob = 1.f - (1.f - b) * (1.f - gb);
            } else if (m == 4) {
                orr = r + gr;
                og = g + gg;
                ob = b + gb;
            } else if (m == 5) {
                orr = r < 0.5f ? 2.f * r * gr : 1.f - 2.f * (1.f - r) * (1.f - gr);
                og = g < 0.5f ? 2.f * g * gg : 1.f - 2.f * (1.f - g) * (1.f - gg);
                ob = b < 0.5f ? 2.f * b * gb : 1.f - 2.f * (1.f - b) * (1.f - gb);
            } else if (a.i[1]) {
                oa = 1.f;  // Normal + opaque gradient fills the layer
            }
            r = r + (orr - r) * p[11];
            g = g + (og - g) * p[11];
            b = b + (ob - b) * p[11];
            al = al + (oa - al) * p[11];
            break;
        }
        case kOpStaticGrain: {
            const uint32_t ix = (uint32_t)(int32_t)std::floor(lx);
            const uint32_t iy = (uint32_t)(int32_t)std::floor(ly);
            const float m = (Hash01(ix, iy, a.salt) - 0.5f) * p[1];
            r = r + m + (Hash01(ix, iy, a.salt ^ 0x68E31DA4u) - 0.5f) * p[0];
            g = g + m + (Hash01(ix, iy, a.salt ^ 0x2C1B3C6Du) - 0.5f) * p[0];
            b = b + m + (Hash01(ix, iy, a.salt ^ 0x297A2D39u) - 0.5f) * p[0];
            break;
        }
        case kOpColorSpace: {
            const float lr = CsDecode(a.i[0], r) * p[9];
            const float lg = CsDecode(a.i[0], g) * p[9];
            const float lb = CsDecode(a.i[0], b) * p[9];
            float orr = CsEncode(a.i[1], p[0] * lr + p[1] * lg + p[2] * lb);
            float og = CsEncode(a.i[1], p[3] * lr + p[4] * lg + p[5] * lb);
            float ob = CsEncode(a.i[1], p[6] * lr + p[7] * lg + p[8] * lb);
            if (a.i[2] == 2) {
                orr = orr < 0.f ? 0.f : orr;
                og = og < 0.f ? 0.f : og;
                ob = ob < 0.f ? 0.f : ob;
            } else if (a.i[2] == 3) {
                orr = OpClamp01(orr);
                og = OpClamp01(og);
                ob = OpClamp01(ob);
            }
            r = r + (orr - r) * p[10];
            g = g + (og - g) * p[10];
            b = b + (ob - b) * p[10];
            break;
        }
        case kOpHotspots: {
            const float w = OpSmooth(p[0], p[0] + p[1], y);
            float s = w;
            if (a.i[0] == 2) {
                const float top = 1.f - p[0] > 1e-4f ? 1.f - p[0] : 1e-4f;
                const float ys = (y - p[0] > 0.f ? y - p[0] : 0.f) / top;
                s = y > 1e-6f ? w * ys / y : 0.f;
            }
            s = s * p[2];
            r = r + (r * s - r) * p[3];
            g = g + (g * s - g) * p[3];
            b = b + (b * s - b) * p[3];
            break;
        }
        default:
            break;
    }
    return F4{r, g, b, al};
}

template <class P>
void ColorOpRender(const ConstView<P>& src, const View<P>& dst, const ColorOpArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        const float ly = args.layer_y0 + (float)y + 0.5f;
        for (int x = 0; x < dst.w; ++x) {
            const F4 s = Traits<P>::load(src.at(x + args.origin_x, y + args.origin_y));
            dst.at(x, y) = Traits<P>::store(
                ColorOp(args, s, args.layer_x0 + (float)x + 0.5f, ly));
        }
    }
}

template void ColorOpRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const ColorOpArgs&);
template void ColorOpRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const ColorOpArgs&);
template void ColorOpRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const ColorOpArgs&);

}  // namespace mrd
