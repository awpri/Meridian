// mrd_core: procedural texture engine (mrd/texture.h). Device mirror:
// core/kernels/mrd_texture_device.h — same statements, same order.
#include "mrd/texture.h"

namespace mrd {
namespace {

constexpr float kTwoPi = 6.28318530717958647692f;
inline float Tc01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
inline float TSmooth(float e0, float e1, float x) {
    if (e1 <= e0) return x < e0 ? 0.f : 1.f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

// Worley F1/F2 with jitter points rotated about their cell centers.
void TexWorley(float fx, float fy, float cell, uint32_t salt, float cs, float sn, float jit,
               float* f1, float* f2) {
    const float lx = fx / cell, ly = fy / cell;
    const int32_t x0 = (int32_t)std::floor(lx), y0 = (int32_t)std::floor(ly);
    float d1 = 1e9f, d2 = 1e9f;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            const int32_t cx = x0 + i, cy = y0 + j;
            const float jx = (Hash01((uint32_t)cx, (uint32_t)cy, salt) - 0.5f) * jit;
            const float jy = (Hash01((uint32_t)cx, (uint32_t)cy, salt ^ 0x51ED2701u) - 0.5f) * jit;
            const float px = (float)cx + 0.5f + cs * jx - sn * jy;
            const float py = (float)cy + 0.5f + sn * jx + cs * jy;
            const float dx = px - lx, dy = py - ly;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d < d1) {
                d2 = d1;
                d1 = d;
            } else if (d < d2) {
                d2 = d;
            }
        }
    }
    *f1 = d1;
    *f2 = d2;
}

}  // namespace

F4 TextureEval(const TextureArgs& a, float lx, float ly, float src_luma) {
    const float* k = a.k;
    const float fx0 = lx * a.inv_dsx, fy0 = ly * a.inv_dsy;  // full-res layer px
    float x = fx0 - a.shx, y = fy0 - a.shy;
    float r = 0.f, g = 0.f, b = 0.f, cov = 1.f;
    const float c = a.cell;
    const uint32_t s = a.salt;
    switch (a.kind) {
        case kTexClouds: {
            const float v = (EvoFbm01(x, y, c, s, a.octaves, a.evo) - 0.5f) * k[0] + 0.5f + k[1];
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexColorSmooth: {
            r = (EvoFbm01(x, y, c, s, a.octaves, a.evo) - 0.5f) * k[0] + 0.5f;
            g = (EvoFbm01(x, y, c, s ^ 0x2C1B3C6Du, a.octaves, a.evo) - 0.5f) * k[0] + 0.5f;
            b = (EvoFbm01(x, y, c, s ^ 0x297A2D39u, a.octaves, a.evo) - 0.5f) * k[0] + 0.5f;
            break;
        }
        case kTexMultColor: {
            const float v = (EvoFbm01(x, y, c, s, a.octaves, a.evo) - 0.5f) * k[0] + 0.5f;
            const float cc = c * k[2];
            const float cr = Tc01(0.5f + (EvoFbm01(x, y, cc, s ^ 0x2C1B3C6Du, 2, a.evo) - 0.5f) * k[3]);
            const float cg = Tc01(0.5f + (EvoFbm01(x, y, cc, s ^ 0x297A2D39u, 2, a.evo) - 0.5f) * k[3]);
            const float cb = Tc01(0.5f + (EvoFbm01(x, y, cc, s ^ 0x68E31DA4u, 2, a.evo) - 0.5f) * k[3]);
            r = v * cr * 2.f;
            g = v * cg * 2.f;
            b = v * cb * 2.f;
            break;
        }
        case kTexPsyko:
        case kTexFlux:
        case kTexFolded:
        case kTexNeurons: {
            // Domain warp by a coarser 2-octave evolving FBM.
            const float wx = EvoFbm01(x, y, c * 1.5f, s ^ 0x27220A95u, 2, a.evo) - 0.5f;
            const float wy = EvoFbm01(x, y, c * 1.5f, s ^ 0x68E31DA4u, 2, a.evo) - 0.5f;
            const float n = EvoFbm01(x + k[2] * wx * c, y + k[2] * wy * c, c, s, a.octaves, a.evo);
            float v;
            if (a.kind == kTexFolded) {
                const float t = n * k[3];
                const float f = t - std::floor(t);
                const float u = 2.f * f - 1.f;
                v = 1.f - (u < 0.f ? -u : u);
            } else if (a.kind == kTexNeurons) {
                const float u = 2.f * n - 1.f;
                const float line = 1.f - (u < 0.f ? -u : u);
                v = std::pow(line < 0.f ? 0.f : line, k[3]);
            } else {
                v = (n - 0.5f) * k[0] + 0.5f;
            }
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexVortex: {
            const float dx = x - k[0], dy = y - k[1];
            const float rr = std::sqrt(dx * dx + dy * dy);
            float t = 1.f - rr * k[2];
            t = t < 0.f ? 0.f : t;
            const float th = k[3] * t * t;
            const float cs = std::cos(th), sn = std::sin(th);
            const float qx = k[0] + cs * dx - sn * dy;
            const float qy = k[1] + sn * dx + cs * dy;
            const float v = (EvoFbm01(qx, qy, c, s, a.octaves, a.evo) - 0.5f) * k[4] + 0.5f;
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexPerspective: {
            const float w = k[6] * lx + k[7] * ly + k[8];
            if (w <= 1e-6f) {  // past the horizon: the faded limit (flat mid gray)
                r = 0.5f;
                g = 0.5f;
                b = 0.5f;
                break;
            }
            const float px = (k[0] * lx + k[1] * ly + k[2]) / w - a.shx;
            const float py = (k[3] * lx + k[4] * ly + k[5]) / w - a.shy;
            const float n = (EvoFbm01(px, py, c, s, a.octaves, a.evo) - 0.5f) * k[10] + 0.5f;
            const float fade = Tc01(w * k[9]);  // fades toward the horizon
            const float v = 0.5f + (n - 0.5f) * fade;
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexRidges: {
            const float wx = EvoFbm01(x, y, c * 2.f, s ^ 0x27220A95u, 2, a.evo) - 0.5f;
            const float wy = EvoFbm01(x, y, c * 2.f, s ^ 0x68E31DA4u, 2, a.evo) - 0.5f;
            const float qx = x + k[2] * wx * c, qy = y + k[2] * wy * c;
            float sum = 0.f, amp = 1.f, norm = 0.f, cc = c;
            for (int i = 0; i < a.octaves; ++i) {
                const float n = EvoNoise01(qx, qy, cc, s + (uint32_t)i * 0x9E3779B9u,
                                           a.evo * (1.f + 0.5f * (float)i));
                const float u = 2.f * n - 1.f;
                const float rg = 1.f - (u < 0.f ? -u : u);
                sum += rg * rg * amp;
                norm += amp;
                amp *= 0.5f;
                cc *= 0.5f;
            }
            const float v = (sum / norm - 0.5f) * k[0] + 0.5f;
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexMicro:
        case kTexNoiseEmboss: {
            // Height field + central-difference gradient (e = cell / 16).
            const float e = c * 0.0625f;
            const int oct = a.octaves;
            const float h = EvoFbm01(x, y, c, s, oct, a.evo);
            const float gx = EvoFbm01(x + e, y, c, s, oct, a.evo) - EvoFbm01(x - e, y, c, s, oct, a.evo);
            const float gy = EvoFbm01(x, y + e, c, s, oct, a.evo) - EvoFbm01(x, y - e, c, s, oct, a.evo);
            if (a.kind == kTexMicro) {
                const float sh = Tc01(0.5f + k[2] * (gx * k[0] + gy * k[1]));
                const float v = sh * (0.6f + 0.4f * h);
                r = v;
                g = v;
                b = v;
            } else {
                // Normal from the gradient; Lambert + Blinn-ish specular.
                const float nx = -gx * k[3], ny = -gy * k[3];
                const float inv = 1.f / std::sqrt(nx * nx + ny * ny + 1.f);
                const float ndl = (nx * k[0] + ny * k[1] + k[2]) * inv;
                const float dif = ndl < 0.f ? 0.f : ndl;
                const float hz = k[2] + 1.f;  // half vector toward a viewer at +z
                const float hl = 1.f / std::sqrt(k[0] * k[0] + k[1] * k[1] + hz * hz);
                float ndh = (nx * k[0] + ny * k[1] + hz) * inv * hl;
                ndh = ndh < 0.f ? 0.f : ndh;
                const float spec = std::pow(ndh, k[4]) * k[5];
                const float base = h;
                r = base * dif + spec;
                g = base * dif + spec;
                b = base * dif + spec;
            }
            break;
        }
        case kTexSpots: {
            const float wx = EvoFbm01(x, y, c * 2.f, s ^ 0x27220A95u, 2, a.evo) - 0.5f;
            const float wy = EvoFbm01(x, y, c * 2.f, s ^ 0x68E31DA4u, 2, a.evo) - 0.5f;
            float f1, f2;
            TexWorley(x + k[2] * wx * c, y + k[2] * wy * c, c, s, 1.f, 0.f, 1.f, &f1, &f2);
            const float v = 1.f - TSmooth(k[3] - k[4], k[3] + k[4], f1);
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexCells: {
            float f1, f2;
            TexWorley(x, y, c, s, k[0], k[1], k[2], &f1, &f2);
            float v;
            if (k[3] < 1.5f) {
                v = 1.f - f1;
            } else if (k[3] < 2.5f) {
                v = Tc01((f2 - f1) * 2.f);
            } else {
                v = f2 * 0.8f;
            }
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexPlasma: {
            const float f = kTwoPi / c;
            const float ph = a.evo * kTwoPi;
            const float dx = x - k[0], dy = y - k[1];
            const float rr = std::sqrt(dx * dx + dy * dy);
            const float v = 0.5f + 0.125f * (std::sin(x * f + ph) +
                                             std::sin(y * f * 1.3f + ph * 1.3f) +
                                             std::sin((x + y) * f * 0.7f + ph * 0.7f) +
                                             std::sin(rr * f * 1.7f - ph * 1.7f));
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexMoire: {
            const float f = kTwoPi / c;
            const float ax = x - k[0], ay = y - k[1];
            const float bx = x - k[2], by = y - k[3];
            const float r1 = std::sqrt(ax * ax + ay * ay);
            const float r2 = std::sqrt(bx * bx + by * by);
            const float v = 0.5f + 0.25f * (std::cos(r1 * f - a.evo * kTwoPi) +
                                            std::cos(r2 * f * k[4] - k[5]));
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexChromaSpiral: {
            const float dx = x - k[0], dy = y - k[1];
            const float rr = std::sqrt(dx * dx + dy * dy) / c;
            float ch[3];
            for (int i = 0; i < 3; ++i) {
                const float th = k[2] * (float)i * rr;
                const float sc = 1.f + k[3] * (float)i;
                const float cs = std::cos(th) / sc, sn = std::sin(th) / sc;
                const float qx = k[0] + cs * dx - sn * dy;
                const float qy = k[1] + sn * dx + cs * dy;
                ch[i] = (EvoFbm01(qx, qy, c, s, a.octaves, a.evo) - 0.5f) * k[4] + 0.5f;
            }
            r = ch[0];
            g = ch[1];
            b = ch[2];
            break;
        }
        case kTexLoops: {
            float ring[3];
            for (int j = 0; j < 3; ++j) {
                float f1, f2;
                TexWorley(x, y, c * k[2 + j], s + (uint32_t)j * 0x3C6EF372u, 1.f, 0.f, 1.f, &f1, &f2);
                const float rad = k[5] * (1.f + 0.25f * std::sin(kTwoPi * (a.evo + (float)j / 3.f)));
                const float d = f1 - rad;
                ring[j] = 1.f - TSmooth(0.f, k[6], d < 0.f ? -d : d);
            }
            r = ring[0];
            g = ring[1];
            b = ring[2];
            break;
        }
        case kTexTiles: {
            const float aa = c * 0.02f;
            float v = 0.f, var = 0.f;
            const int shape = (int)(k[2] + 0.5f);
            if (shape == 2 || shape == 3) {
                // Line families: triangles (normals at 90/30/150 deg, spacing
                // c*sqrt3/2) or diamonds (normals at +-45 deg, spacing c/sqrt2).
                const float h = shape == 2 ? c * 0.8660254f : c * 0.70710678f;
                const int fam = shape == 2 ? 3 : 2;
                float dmin = 1e9f, id0 = 0.f, id1 = 0.f;
                for (int i = 0; i < fam; ++i) {
                    float nx, ny;
                    if (shape == 2) {
                        nx = i == 0 ? 0.f : (i == 1 ? 0.8660254f : -0.8660254f);
                        ny = i == 0 ? 1.f : 0.5f;
                    } else {
                        nx = 0.70710678f;
                        ny = i == 0 ? 0.70710678f : -0.70710678f;
                    }
                    const float u = (x * nx + y * ny) / h;
                    const float fu = u - std::floor(u);
                    const float dd = (fu < 0.5f ? fu : 1.f - fu) * h;
                    dmin = dd < dmin ? dd : dmin;
                    if (i == 0) id0 = std::floor(u);
                    if (i == 1) id1 = std::floor(u);
                }
                const float gw = k[4] * c * 0.25f;
                v = TSmooth(gw, gw + aa, dmin);
                var = Hash01((uint32_t)(int32_t)id0, (uint32_t)(int32_t)id1, s);
            } else {
                const float bf = y / (c * 0.8660254f);
                const float af = (x - bf * c * 0.5f) / c;
                const float a0 = std::floor(af), b0 = std::floor(bf);
                float best = 1e30f, ccx = 0.f, ccy = 0.f, la0 = 0.f, lb0 = 0.f;
                for (int j = 0; j < 2; ++j) {
                    for (int i = 0; i < 2; ++i) {
                        const float la = a0 + (float)i, lb = b0 + (float)j;
                        const float px = la * c + lb * c * 0.5f;
                        const float py = lb * c * 0.8660254f;
                        const float ex = x - px, ey = y - py;
                        const float d2 = ex * ex + ey * ey;
                        if (d2 < best) {
                            best = d2;
                            ccx = px;
                            ccy = py;
                            la0 = la;
                            lb0 = lb;
                        }
                    }
                }
                const float qx = x - ccx, qy = y - ccy;
                const float ax = qx < 0.f ? -qx : qx;
                const float p1 = 0.5f * qx + 0.8660254f * qy;
                const float p2 = 0.5f * qx - 0.8660254f * qy;
                const float a1 = p1 < 0.f ? -p1 : p1, a2 = p2 < 0.f ? -p2 : p2;
                float d = ax > a1 ? (ax > a2 ? ax : a2) : (a1 > a2 ? a1 : a2);
                const float rq = std::sqrt(qx * qx + qy * qy);
                if (shape == 4) {
                    const float th = std::atan2(qy, qx);
                    d = d * (1.f + k[3] * 0.5f * std::cos(6.f * th));
                } else {
                    d = d + (rq - d) * k[3];
                }
                const float edge = 0.5f * c * (1.f - k[4]);
                v = 1.f - TSmooth(edge - aa, edge, d);
                var = Hash01((uint32_t)(int32_t)la0, (uint32_t)(int32_t)lb0, s);
            }
            v = v * (1.f - k[5] * var);
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexWeave: {
            const float px = x / c, py = y / c;
            const float row = std::floor(py + 0.5f), col = std::floor(px + 0.5f);
            const float hp = 0.5f + 0.5f * std::cos(kTwoPi * py);
            const float vp = 0.5f + 0.5f * std::cos(kTwoPi * px);
            const float nh = EvoFbm01(x, row * c * 7.31f, c * k[3], s, a.octaves, a.evo + k[4]);
            const float nv = EvoFbm01(col * c * 7.31f, y, c * k[3], s ^ 0x5851F42Du, a.octaves,
                                      a.evo + k[5]);
            const float par = row + col - 2.f * std::floor((row + col) * 0.5f);
            const float hs = hp * (0.6f + 0.4f * nh), vs = vp * (0.6f + 0.4f * nv);
            const float v = par < 0.5f ? (hs > vs * 0.55f ? hs : vs * 0.55f)
                                       : (vs > hs * 0.55f ? vs : hs * 0.55f);
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexNoisePaint: {
            const float ang = EvoFbm01(x, y, c * 2.f, s ^ 0x27220A95u, 2, a.evo) * kTwoPi * 2.f;
            const float sx = std::cos(ang) * k[2], sy = std::sin(ang) * k[2];
            float acc = 0.f;
            for (int i = -4; i <= 4; ++i) {
                const float qx = x + sx * (float)i, qy = y + sy * (float)i;
                acc += Hash01((uint32_t)(int32_t)std::floor(qx / k[3]),
                              (uint32_t)(int32_t)std::floor(qy / k[3]), s ^ 0x68E31DA4u);
            }
            const float streak = acc / 9.f;
            const float base = (EvoFbm01(x, y, c, s, a.octaves, a.evo) - 0.5f) * k[4] + 0.5f;
            const float v = base * (0.65f + 0.7f * (streak - 0.5f));
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexPsykoBlobs: {
            float f1, f2;
            TexWorley(x, y, c, s, 1.f, 0.f, 1.f, &f1, &f2);
            const float blob = 1.f - TSmooth(k[3] - k[4], k[3] + k[4], f1);
            const float v = src_luma * k[2] + blob * k[5];
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexPsykoStripes: {
            const float u = (x * k[0] + y * k[1]) / c;
            const float st = 0.5f + 0.5f * std::sin(kTwoPi * u);
            const float v = src_luma * k[2] + st * k[3];
            r = v;
            g = v;
            b = v;
            break;
        }
        case kTexGrid: {
            const float w = k[6] * lx + k[7] * ly + k[8];
            r = 1.f;
            g = 1.f;
            b = 1.f;
            if (w <= 1e-6f) {
                cov = 0.f;
                break;
            }
            const float pu = (k[0] * lx + k[1] * ly + k[2]) / w - a.shx;
            const float pv = (k[3] * lx + k[4] * ly + k[5]) / w - a.shy;
            const float fu = pu / c - std::floor(pu / c);
            const float fv = pv / c - std::floor(pv / c);
            const float du = (fu < 0.5f ? fu : 1.f - fu) * c;
            const float dv = (fv < 0.5f ? fv : 1.f - fv) * c;
            const float dm = du < dv ? du : dv;
            const float hw = k[10] * c * 0.5f;
            cov = (1.f - TSmooth(hw, hw + c * 0.02f, dm)) * Tc01(w * k[9]);
            break;
        }
        case kTexShape: {
            const float dx = x - k[0], dy = y - k[1];
            const float rr = std::sqrt(dx * dx + dy * dy);
            const float th = std::atan2(dy, dx) + k[7] + k[6] * rr / k[2];
            const float lobe = 0.5f + 0.5f * std::cos(k[3] * th);
            const float rs = k[2] * (1.f - k[4] * (1.f - std::pow(lobe, k[5])));
            const float d = rr - rs;
            if (k[9] > 0.f) {
                const float ad = d < 0.f ? -d : d;
                cov = 1.f - TSmooth(k[9] * 0.5f - k[8], k[9] * 0.5f + k[8], ad);
            } else {
                cov = 1.f - TSmooth(-k[8], k[8], d);
            }
            r = 1.f;
            g = 1.f;
            b = 1.f;
            break;
        }
        default:
            break;
    }
    return F4{r, g, b, cov};
}

F4 TexturePixel(const TextureArgs& a, const F4& src, float lx, float ly) {
    const F4 t = TextureEval(a, lx, ly, 0.2126f * src.r + 0.7152f * src.g + 0.0722f * src.b);
    float tr = t.r, tg = t.g, tb = t.b;
    if (a.color_mode >= 2) {
        const float v = 0.2126f * tr + 0.7152f * tg + 0.0722f * tb;
        if (a.color_mode == 2) {
            tr = v;
            tg = v;
            tb = v;
        } else if (a.color_mode == 3) {
            const float u = Tc01(v);
            tr = a.c0[0] + (a.c1[0] - a.c0[0]) * u;
            tg = a.c0[1] + (a.c1[1] - a.c0[1]) * u;
            tb = a.c0[2] + (a.c1[2] - a.c0[2]) * u;
        } else {
            const float ph = v * a.psy_cycles + a.psy_phase;
            tr = 0.5f + 0.5f * std::cos(kTwoPi * ph);
            tg = 0.5f + 0.5f * std::cos(kTwoPi * (ph + 0.33333333f));
            tb = 0.5f + 0.5f * std::cos(kTwoPi * (ph + 0.66666667f));
        }
    }
    float r = src.r, g = src.g, b = src.b, al = src.a;
    float orr = tr, og = tg, ob = tb, oa = al;
    if (a.blend == 2) {
        orr = r * tr;
        og = g * tg;
        ob = b * tb;
    } else if (a.blend == 3) {
        orr = 1.f - (1.f - r) * (1.f - tr);
        og = 1.f - (1.f - g) * (1.f - tg);
        ob = 1.f - (1.f - b) * (1.f - tb);
    } else if (a.blend == 4) {
        orr = r + tr;
        og = g + tg;
        ob = b + tb;
    } else if (a.blend == 5) {
        orr = r < 0.5f ? 2.f * r * tr : 1.f - 2.f * (1.f - r) * (1.f - tr);
        og = g < 0.5f ? 2.f * g * tg : 1.f - 2.f * (1.f - g) * (1.f - tg);
        ob = b < 0.5f ? 2.f * b * tb : 1.f - 2.f * (1.f - b) * (1.f - tb);
    } else if (a.fill) {
        oa = 1.f;
    }
    const float op = a.opacity * t.a;  // coverage (shapes, grid lines)
    r = r + (orr - r) * op;
    g = g + (og - g) * op;
    b = b + (ob - b) * op;
    al = al + (oa - al) * op;
    return F4{r, g, b, al};
}

template <class P>
void TextureRender(const ConstView<P>& src, const View<P>& dst, const TextureArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        const float ly = args.layer_y0 + (float)y + 0.5f;
        for (int x = 0; x < dst.w; ++x) {
            const F4 s = Traits<P>::load(src.at(x + args.origin_x, y + args.origin_y));
            dst.at(x, y) =
                Traits<P>::store(TexturePixel(args, s, args.layer_x0 + (float)x + 0.5f, ly));
        }
    }
}

template void TextureRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const TextureArgs&);
template void TextureRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const TextureArgs&);
template void TextureRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const TextureArgs&);

}  // namespace mrd
