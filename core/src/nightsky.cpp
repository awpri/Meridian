// mrd_core: the night sky (mrd/nightsky.h). Device mirror:
// core/kernels/mrd_nightsky_device.h — SkyStarAt and SkyPixel are written
// statement-for-statement with MrdSkyStarAt / MrdSkyPixel; change both.
#include "mrd/nightsky.h"

#include <cmath>
#include <vector>

#include "mrd/noise.h"
#include "mrd_stars_table.h"

namespace mrd {
namespace {

constexpr uint32_t kStarWords[2 * MRD_STAR_COUNT] = {MRD_STAR_WORDS};
constexpr uint32_t kBandStart[MRD_SKY_BANDS + 1] = {MRD_SKY_BAND_START};
constexpr uint32_t kCellStart[MRD_SKY_CELLS + 1] = {MRD_SKY_CELL_START};

constexpr double kDeg = 3.14159265358979323846 / 180.0;

void Mul3(const double a[9], const double b[9], double o[9]) {
    double t[9];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) t[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
    for (int i = 0; i < 9; ++i) o[i] = t[i];
}

// Active rotation about z by phi (radians).
void RotZ(double phi, double m[9]) {
    const double c = std::cos(phi), s = std::sin(phi);
    const double t[9] = {c, -s, 0.0, s, c, 0.0, 0.0, 0.0, 1.0};
    for (int i = 0; i < 9; ++i) m[i] = t[i];
}

inline float SkyClamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

inline float SkySmooth(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

}  // namespace

double SkyJulianDay(int year, int month, double day) {
    int y = year, m = month;
    if (m <= 2) {
        y -= 1;
        m += 12;
    }
    const double a = std::floor(y / 100.0);
    const double b = 2.0 - a + std::floor(a / 4.0);
    return std::floor(365.25 * (y + 4716)) + std::floor(30.6001 * (m + 1)) + day + b - 1524.5;
}

double SkyGmstDeg(double jd) {
    const double t = (jd - 2451545.0) / 36525.0;
    double g = 280.46061837 + 360.98564736629 * (jd - 2451545.0) + 0.000387933 * t * t - t * t * t / 38710000.0;
    g = std::fmod(g, 360.0);
    return g < 0.0 ? g + 360.0 : g;
}

void SkyPrecessionMatrix(double jd, double P[9]) {
    // IAU 1976 (Meeus 21.2): zeta, z, theta in arcseconds, T centuries from J2000.
    const double t = (jd - 2451545.0) / 36525.0;
    const double zeta = (2306.2181 * t + 0.30188 * t * t + 0.017998 * t * t * t) / 3600.0 * kDeg;
    const double z = (2306.2181 * t + 1.09468 * t * t + 0.018203 * t * t * t) / 3600.0 * kDeg;
    const double th = (2004.3109 * t - 0.42665 * t * t - 0.041833 * t * t * t) / 3600.0 * kDeg;
    // v' = Rz(z) Ry'(theta) Rz(zeta) v, Ry'(theta) = [[cos, 0, -sin], [0, 1, 0], [sin, 0, cos]].
    double a[9], b[9];
    RotZ(zeta, a);
    const double ct = std::cos(th), st = std::sin(th);
    const double ry[9] = {ct, 0.0, -st, 0.0, 1.0, 0.0, st, 0.0, ct};
    Mul3(ry, a, b);
    RotZ(z, a);
    Mul3(a, b, P);
}

void SkyHorizonMatrix(double lat_deg, double lst_deg, double H[9]) {
    // Hour-angle frame (Rz(-LST)), then East / North / Up.
    double r[9];
    RotZ(-lst_deg * kDeg, r);
    const double sp = std::sin(lat_deg * kDeg), cp = std::cos(lat_deg * kDeg);
    const double e[9] = {0.0, 1.0, 0.0, -sp, 0.0, cp, cp, 0.0, sp};
    Mul3(e, r, H);
}

void SkySetup(const SkyView& v, SkyArgs* a) {
    const double ut_day = v.day + (v.hour + v.minute / 60.0 - v.utc_offset) / 24.0;
    const double jd = SkyJulianDay(v.year, v.month, ut_day);
    const double lst = SkyGmstDeg(jd) + v.lon;
    double P[9], H[9], E[9];
    SkyPrecessionMatrix(jd, P);
    SkyHorizonMatrix(v.lat, lst, H);
    Mul3(H, P, E);  // J2000 -> East / North / Up
    // Camera rows (ENU): right, up, forward; roll turns right / up about forward.
    const double az = v.az * kDeg, al = v.alt * kDeg, ro = v.roll * kDeg;
    const double f[3] = {std::sin(az) * std::cos(al), std::cos(az) * std::cos(al), std::sin(al)};
    const double r0[3] = {std::cos(az), -std::sin(az), 0.0};
    const double u0[3] = {r0[1] * f[2] - r0[2] * f[1], r0[2] * f[0] - r0[0] * f[2], r0[0] * f[1] - r0[1] * f[0]};
    const double cr = std::cos(ro), sr = std::sin(ro);
    const double C[9] = {r0[0] * cr + u0[0] * sr, r0[1] * cr + u0[1] * sr, r0[2] * cr + u0[2] * sr,
                         u0[0] * cr - r0[0] * sr, u0[1] * cr - r0[1] * sr, u0[2] * cr - r0[2] * sr,
                         f[0],                    f[1],                    f[2]};
    double M[9];
    Mul3(C, E, M);
    for (int i = 0; i < 9; ++i) a->M[i] = (float)M[i];
    for (int i = 0; i < 3; ++i) a->U[i] = (float)E[6 + i];
    for (int i = 0; i < 3; ++i) a->upc[i] = (float)(M[i * 3] * E[6] + M[i * 3 + 1] * E[7] + M[i * 3 + 2] * E[8]);
    a->fisheye = v.fisheye;
    const double half = 0.5 * v.fov * kDeg;
    a->focal = (float)(v.fisheye ? 0.5 * v.width_px / half : 0.5 * v.width_px / std::tan(half < 1.55 ? half : 1.55));
    a->cx = (float)v.cx;
    a->cy = (float)v.cy;
    // The brightest possible star (V -1.46, sqrt F 3.105): sigma x 1.63, window 3 sigma; + 1 px.
    const double rmax = 3.0 * a->size * (0.7 + 0.3 * 3.105) + 1.0;
    a->reach = (float)(rmax / a->focal + 1e-4);
}

int SkyStarCount() { return MRD_STAR_COUNT; }

void SkyStarCatalog(int index, float* ra, float* dec, float* vmag) {
    const uint32_t w0 = kStarWords[2 * index], w1 = kStarWords[2 * index + 1];
    *ra = (float)(w0 & 0xFFFFFFu) * 3.7450702829e-07f;
    *dec = (float)(w1 & 0xFFFFFFu) * 1.8725352527e-07f - 1.5707963268f;
    *vmag = (float)(w0 >> 24) / 30.f - 2.f;
}

SkyStar SkyStarAt(const SkyArgs& a, int k) {
    SkyStar s;
    const uint32_t w0 = kStarWords[2 * k], w1 = kStarWords[2 * k + 1];
    const float ra = (float)(w0 & 0xFFFFFFu) * 3.7450702829e-07f;
    const float dec = (float)(w1 & 0xFFFFFFu) * 1.8725352527e-07f - 1.5707963268f;
    const float vm = (float)(w0 >> 24) / 30.f - 2.f;
    const float temp = 2000.f * std::exp((float)(w1 >> 24) * 0.0117479697f);
    const float cd = std::cos(dec);
    const float vx = cd * std::cos(ra), vy = cd * std::sin(ra), vz = std::sin(dec);
    const float cx = a.M[0] * vx + a.M[1] * vy + a.M[2] * vz;
    const float cy = a.M[3] * vx + a.M[4] * vy + a.M[5] * vz;
    const float cz = a.M[6] * vx + a.M[7] * vy + a.M[8] * vz;
    const float sa = a.U[0] * vx + a.U[1] * vy + a.U[2] * vz;
    if (a.hide != 0 && sa < 0.f) return s;
    if (a.fisheye != 0) {
        const float th = std::acos(cz < -1.f ? -1.f : (cz > 1.f ? 1.f : cz));
        const float l = std::sqrt(cx * cx + cy * cy);
        s.x = l > 1e-9f ? a.cx + a.focal * th * cx / l : a.cx;
        s.y = l > 1e-9f ? a.cy - a.focal * th * cy / l : a.cy;
    } else {
        if (cz <= 1e-6f) return s;
        s.x = a.cx + a.focal * cx / cz;
        s.y = a.cy - a.focal * cy / cz;
    }
    const float air = 1.f / (sa > 0.05f ? sa : 0.05f);
    const float ve = vm + a.extinction * (air - 1.f);
    const float fade = 1.f - SkySmooth(a.mag_limit - 0.5f, a.mag_limit, ve);
    if (fade <= 0.f) return s;
    const float sf = std::sqrt(std::exp(-0.9210340372f * (ve - 1.f)));
    const float ph = a.tau + Hash01((uint32_t)k, 7u, a.salt) * 97.f;
    const float fi = std::floor(ph);
    const float fr = ph - fi;
    const float h0 = Hash01((uint32_t)k, (uint32_t)(int)fi, a.salt);
    const float h1 = Hash01((uint32_t)k, (uint32_t)((int)fi + 1), a.salt);
    const float n = h0 + (h1 - h0) * fr * fr * (3.f - 2.f * fr);
    const float lowk = (air - 1.f) / 3.f;
    const float tw = 1.f + a.twinkle * (2.f * n - 1.f) * (0.5f + 0.5f * (lowk < 1.f ? lowk : 1.f));
    s.amp = a.brightness * sf * fade * tw;
    s.sigma = a.size * (0.7f + 0.3f * (sf < 4.f ? sf : 4.f));
    // Blackbody color (Helland's fit), normalized, then mixed toward white.
    const float t = temp / 100.f;
    float br = t <= 66.f ? 1.f : SkyClamp01(1.29293618606f * std::pow(t - 60.f, -0.1332047592f));
    float bg = t <= 66.f ? SkyClamp01(0.39008157877f * std::log(t) - 0.63184144379f)
                         : SkyClamp01(1.1298908609f * std::pow(t - 60.f, -0.0755148492f));
    float bb = t >= 66.f ? 1.f : (t <= 19.f ? 0.f : SkyClamp01(0.54320678911f * std::log(t - 10.f) - 1.19625408914f));
    float mx = br > bg ? br : bg;
    mx = mx > bb ? mx : bb;
    mx = mx > 1e-6f ? mx : 1e-6f;
    s.r = 1.f + (br / mx - 1.f) * a.color;
    s.g = 1.f + (bg / mx - 1.f) * a.color;
    s.b = 1.f + (bb / mx - 1.f) * a.color;
    return s;
}

F4 SkyPixel(const SkyArgs& a, const SkyStar* stars, float lx, float ly, const F4& src) {
    const float px = (lx - a.cx) / a.focal, py = (a.cy - ly) / a.focal;
    float dx, dy, dz;
    bool valid = true;
    if (a.fisheye != 0) {
        const float th = std::sqrt(px * px + py * py);
        valid = th <= 3.14159265f;
        const float st = std::sin(th);
        dx = th > 1e-9f ? st * px / th : 0.f;
        dy = th > 1e-9f ? st * py / th : 0.f;
        dz = std::cos(th);
    } else {
        const float inv = 1.f / std::sqrt(px * px + py * py + 1.f);
        dx = px * inv;
        dy = py * inv;
        dz = inv;
    }
    const float sap = a.upc[0] * dx + a.upc[1] * dy + a.upc[2] * dz;
    float ar = 0.f, ag = 0.f, ab = 0.f;
    if (valid) {
        const float vx = a.M[0] * dx + a.M[3] * dy + a.M[6] * dz;
        const float vy = a.M[1] * dx + a.M[4] * dy + a.M[7] * dz;
        const float vz = a.M[2] * dx + a.M[5] * dy + a.M[8] * dz;
        const float decp = std::asin(vz < -1.f ? -1.f : (vz > 1.f ? 1.f : vz));
        float rap = std::atan2(vy, vx);
        rap = rap < 0.f ? rap + 6.2831853072f : rap;
        int b0 = (int)std::floor((decp - a.reach + 1.5707963268f) / 0.0698131701f);
        int b1 = (int)std::floor((decp + a.reach + 1.5707963268f) / 0.0698131701f);
        b0 = b0 < 0 ? 0 : b0;
        b1 = b1 > MRD_SKY_BANDS - 1 ? MRD_SKY_BANDS - 1 : b1;
        const float hs = std::sin(0.5f * a.reach);
        for (int b = b0; b <= b1; ++b) {
            const int nb = (int)(kBandStart[b + 1] - kBandStart[b]);
            float lo = -1.5707963268f + (float)b * 0.0698131701f;
            float hi = lo + 0.0698131701f;
            lo = lo > decp - a.reach ? lo : decp - a.reach;
            hi = hi < decp + a.reach ? hi : decp + a.reach;
            lo = lo < 0.f ? -lo : lo;
            hi = hi < 0.f ? -hi : hi;
            const float cdm = std::cos(lo > hi ? lo : hi);
            int i0 = 0, i1 = nb - 1;
            if (cdm > 1e-6f && hs < cdm) {
                const float dra = 2.f * std::asin(hs / cdm);
                i0 = (int)std::floor((rap - dra) / 6.2831853072f * (float)nb);
                i1 = (int)std::floor((rap + dra) / 6.2831853072f * (float)nb);
                if (i1 - i0 + 1 >= nb) {
                    i0 = 0;
                    i1 = nb - 1;
                }
            }
            for (int i = i0; i <= i1; ++i) {
                const int c = (int)kBandStart[b] + (i % nb + nb) % nb;
                for (uint32_t k = kCellStart[c]; k < kCellStart[c + 1]; ++k) {
                    if ((float)(kStarWords[2 * k] >> 24) / 30.f - 2.f > a.mag_limit) break;
                    const SkyStar& s = stars[k];
                    if (s.amp == 0.f) continue;
                    const float ex = lx - s.x, ey = ly - s.y;
                    const float d2 = ex * ex + ey * ey;
                    const float r2 = 9.f * s.sigma * s.sigma;
                    if (d2 >= r2) continue;
                    const float q = 1.f - d2 / r2;
                    const float w = s.amp * std::exp(-0.5f * d2 / (s.sigma * s.sigma)) * q * q;
                    ar += w * s.r;
                    ag += w * s.g;
                    ab += w * s.b;
                }
            }
        }
    }
    if (a.mode == 2) {
        float br, bg, bb;
        if (a.hide != 0 && sap < 0.f) {
            br = a.ground[0];
            bg = a.ground[1];
            bb = a.ground[2];
        } else {
            const float alt = std::asin(sap < -1.f ? -1.f : (sap > 1.f ? 1.f : sap));
            const float g = a.glow_amount * std::exp(-(alt > 0.f ? alt : 0.f) / a.glow_height);
            br = a.sky[0] + a.glow[0] * g;
            bg = a.sky[1] + a.glow[1] * g;
            bb = a.sky[2] + a.glow[2] * g;
        }
        return F4{br + ar, bg + ag, bb + ab, 1.f};
    }
    // Over Layer: the stars as light over the layer (straight in, straight out).
    float ga = ar > ag ? ar : ag;
    ga = ga > ab ? ga : ab;
    ga = ga > 1.f ? 1.f : (ga < 0.f ? 0.f : ga);
    const float oa = src.a + ga * (1.f - src.a);
    const float inv = 1.f / (oa > 1e-6f ? oa : 1e-6f);
    return F4{(src.r * src.a + ar) * inv, (src.g * src.a + ag) * inv, (src.b * src.a + ab) * inv, oa};
}

template <class P>
void SkyRender(const ConstView<P>& src, const View<P>& dst, const SkyArgs& a) {
    std::vector<SkyStar> stars(MRD_STAR_COUNT);
    for (int k = 0; k < MRD_STAR_COUNT; ++k) stars[(size_t)k] = SkyStarAt(a, k);
    for (int y = 0; y < dst.h; ++y) {
        const float ly = a.layer_y0 + (float)y + 0.5f;
        for (int x = 0; x < dst.w; ++x) {
            const F4 s = Traits<P>::load(src.at(x + a.origin_x, y + a.origin_y));
            dst.at(x, y) = Traits<P>::store(SkyPixel(a, stars.data(), a.layer_x0 + (float)x + 0.5f, ly, s));
        }
    }
}

template void SkyRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const SkyArgs&);
template void SkyRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const SkyArgs&);
template void SkyRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const SkyArgs&);

}  // namespace mrd
