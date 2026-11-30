// mrd_core: built-in color spaces (see mrd/colorspace.h). Device mirror:
// core/kernels/mrd_colorspace_device.h — same statements, same literals.
#include "mrd/colorspace.h"

#include <cmath>

namespace mrd {
namespace {

inline float CsLog10(float x) { return std::log(x) * 0.43429448190325182765f; }
inline float CsLog2(float x) { return std::log(x) * 1.44269504088896340736f; }
inline float CsPow10(float x) { return std::exp(x * 2.30258509299404568402f); }
inline float CsExp2(float x) { return std::exp(x * 0.69314718055994530942f); }
inline float CsSign(float v, float m) { return v < 0.f ? -m : m; }

struct Prim {
    double rx, ry, gx, gy, bx, by, wx, wy;
};

// Chromaticities (OCIO builtins / vendor papers), indexed by CsGamut.
constexpr Prim kPrims[kGamutCount] = {
    {0.64, 0.33, 0.30, 0.60, 0.15, 0.06, 0.3127, 0.3290},                        // Rec.709
    {0.708, 0.292, 0.170, 0.797, 0.131, 0.046, 0.3127, 0.3290},                  // Rec.2020
    {0.680, 0.320, 0.265, 0.690, 0.150, 0.060, 0.3127, 0.3290},                  // P3-D65
    {0.680, 0.320, 0.265, 0.690, 0.150, 0.060, 0.314, 0.351},                    // DCI-P3
    {0.7347, 0.2653, 0.0, 1.0, 0.0001, -0.0770, 0.32168, 0.33767},               // AP0
    {0.713, 0.293, 0.165, 0.830, 0.128, 0.044, 0.32168, 0.33767},                // AP1
    {0.684, 0.313, 0.221, 0.848, 0.0861, -0.102, 0.3127, 0.3290},                // ARRI WG3
    {0.7347, 0.2653, 0.1424, 0.8576, 0.0991, -0.0308, 0.3127, 0.3290},           // ARRI WG4
    {0.730, 0.280, 0.140, 0.855, 0.100, -0.050, 0.3127, 0.3290},                 // S-Gamut3
    {0.766, 0.275, 0.225, 0.800, 0.089, -0.087, 0.3127, 0.3290},                 // S-Gamut3.Cine
    {0.730, 0.280, 0.165, 0.840, 0.100, -0.030, 0.3127, 0.3290},                 // V-Gamut
    {0.780308, 0.304253, 0.121595, 1.493994, 0.095612, -0.084589, 0.3127, 0.3290},  // RWG
    {0.74, 0.27, 0.17, 1.14, 0.08, -0.10, 0.3127, 0.3290},                       // Cinema Gamut
    {0.8000, 0.3130, 0.1682, 0.9877, 0.0790, -0.1155, 0.3127, 0.3290},           // DaVinci WG
    {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.3127, 0.3290},                              // XYZ (D65 white)
};

void Mul3(const double a[9], const double b[9], double o[9]) {
    double t[9];
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) t[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
    for (int i = 0; i < 9; ++i) o[i] = t[i];
}

void Inv3(const double m[9], double o[9]) {
    const double c0 = m[4] * m[8] - m[5] * m[7], c1 = m[5] * m[6] - m[3] * m[8], c2 = m[3] * m[7] - m[4] * m[6];
    const double id = 1.0 / (m[0] * c0 + m[1] * c1 + m[2] * c2);
    const double t[9] = {c0 * id, (m[2] * m[7] - m[1] * m[8]) * id, (m[1] * m[5] - m[2] * m[4]) * id,
                         c1 * id, (m[0] * m[8] - m[2] * m[6]) * id, (m[2] * m[3] - m[0] * m[5]) * id,
                         c2 * id, (m[1] * m[6] - m[0] * m[7]) * id, (m[0] * m[4] - m[1] * m[3]) * id};
    for (int i = 0; i < 9; ++i) o[i] = t[i];
}

void WhiteXyz(const Prim& p, double w[3]) {
    w[0] = p.wx / p.wy;
    w[1] = 1.0;
    w[2] = (1.0 - p.wx - p.wy) / p.wy;
}

// RGB -> XYZ (white at Y = 1): the primaries' xyz columns scaled so that
// RGB (1, 1, 1) lands on the white.
void RgbToXyz(int g, double m[9]) {
    if (g == kGamutXyzD65) {
        for (int i = 0; i < 9; ++i) m[i] = (i % 4 == 0) ? 1.0 : 0.0;
        return;
    }
    const Prim& p = kPrims[g];
    const double P[9] = {p.rx, p.gx, p.bx, p.ry, p.gy, p.by, 1.0 - p.rx - p.ry, 1.0 - p.gx - p.gy,
                         1.0 - p.bx - p.by};
    double iP[9], w[3];
    Inv3(P, iP);
    WhiteXyz(p, w);
    for (int c = 0; c < 3; ++c) {
        const double s = iP[c * 3] * w[0] + iP[c * 3 + 1] * w[1] + iP[c * 3 + 2] * w[2];
        for (int r = 0; r < 3; ++r) m[r * 3 + c] = P[r * 3 + c] * s;
    }
}

}  // namespace

float CsEncode(int tf, float v) {
    const float a = v < 0.f ? -v : v;
    switch (tf) {
        case kTfSrgb:
            return CsSign(v, a <= 0.0031308f ? 12.92f * a : 1.055f * std::pow(a, 0.41666666666666667f) - 0.055f);
        case kTfGamma22:
            return CsSign(v, std::pow(a, 0.45454545454545454f));
        case kTfGamma24:
            return CsSign(v, std::pow(a, 0.41666666666666667f));
        case kTfGamma26:
            return CsSign(v, std::pow(a, 0.38461538461538462f));
        case kTfPq: {
            const float y = std::pow(a * 0.01f, 0.1593017578125f);
            return CsSign(v, std::pow((0.8359375f + 18.8515625f * y) / (1.f + 18.6875f * y), 78.84375f));
        }
        case kTfHlg:
            return CsSign(v, a < 0.25f ? std::sqrt(a) : 0.17883277f * std::log(a - 0.07116723f) + 0.80782559016f);
        case kTfAcescct:
            return v <= 0.0078125f ? 10.5402377416545f * v + 0.0729055341958355f : (CsLog2(v) + 9.72f) / 17.52f;
        case kTfAcescc:
            if (v <= 0.f) return -0.3584474886f;
            return v < 3.0517578125e-05f ? (CsLog2(1.52587890625e-05f + v * 0.5f) + 9.72f) / 17.52f
                                         : (CsLog2(v) + 9.72f) / 17.52f;
        case kTfLogC3:
            return v > 0.0105909905f ? 0.2471896383f * CsLog10(5.5555555556f * v + 0.052272275f) + 0.3855369987f
                                     : 5.3676547949f * v + 0.092809357f;
        case kTfLogC4:
            return v >= -0.0180569961199f
                       ? 0.0647954196341293f * CsLog2(2231.82630906769f * v + 64.f) - 0.295908392682586f
                       : (v + 0.0180569961199f) / 0.1135972086f;
        case kTfSLog3:
            return v >= 0.01125f ? (420.f + CsLog10((v + 0.01f) / 0.19f) * 261.5f) / 1023.f
                                 : (v * 6774.2484171467f + 95.f) / 1023.f;
        case kTfVLog:
            return v < 0.01f ? 5.6f * v + 0.125f : 0.241514f * CsLog10(v + 0.00873f) + 0.598206f;
        case kTfLog3G10: {
            const float x = v + 0.01f;
            return x < 0.f ? x * 15.1927f : 0.224282f * CsLog10(x * 155.975327f + 1.f);
        }
        case kTfCLog3: {
            const float x = v / 0.9f;
            if (x < -0.014f) return -0.36726845f * CsLog10(-x * 14.98325f + 1.f) + 0.12783901f;
            return x <= 0.014f ? 1.9754798f * x + 0.12512219f : 0.36726845f * CsLog10(x * 14.98325f + 1.f) + 0.12240537f;
        }
        case kTfCLog2: {
            const float x = v / 0.9f;
            return x < 0.f ? -0.24136077f * CsLog10(-x * 87.099375f + 1.f) + 0.092864125f
                           : 0.24136077f * CsLog10(x * 87.099375f + 1.f) + 0.092864125f;
        }
        case kTfFLog:
            return v < 0.00089f ? 8.735631f * v + 0.092864f : 0.344676f * CsLog10(0.555556f * v + 0.009468f) + 0.790453f;
        case kTfAppleLog:
            if (v >= 0.01f) return 0.08550479f * CsLog2(v + 0.00964052f) + 0.69336945f;
            return v >= -0.05641088f ? 47.28711236f * (v + 0.05641088f) * (v + 0.05641088f) : 0.f;
        case kTfDaVinci:
            return v <= 0.00262409f ? v * 10.44426855f : 0.07329248f * (CsLog2(v + 0.0075f) + 7.f);
        default:
            return v;
    }
}

namespace {

float CsDecodeCurve(int tf, float v) {
    const float a = v < 0.f ? -v : v;
    switch (tf) {
        case kTfSrgb:
            return CsSign(v, a <= 0.04045f ? a / 12.92f : std::pow((a + 0.055f) / 1.055f, 2.4f));
        case kTfGamma22:
            return CsSign(v, std::pow(a, 2.2f));
        case kTfGamma24:
            return CsSign(v, std::pow(a, 2.4f));
        case kTfGamma26:
            return CsSign(v, std::pow(a, 2.6f));
        case kTfPq: {
            const float x = std::pow(a < 1.f ? a : 1.f, 0.012683313515656f);
            const float n = x - 0.8359375f > 0.f ? x - 0.8359375f : 0.f;
            return CsSign(v, std::pow(n / (18.8515625f - 18.6875f * x), 6.277394636015326f) * 100.f);
        }
        case kTfHlg:
            return CsSign(v, a < 0.5f ? a * a : 0.07116723f + std::exp((a - 0.80782559016f) / 0.17883277f));
        case kTfAcescct:
            return v <= 0.155251141552511f ? (v - 0.0729055341958355f) / 10.5402377416545f
                                           : CsExp2(v * 17.52f - 9.72f);
        case kTfAcescc:
            return v < -0.301369863f ? (CsExp2(v * 17.52f - 9.72f) - 1.52587890625e-05f) * 2.f
                                     : CsExp2(v * 17.52f - 9.72f);
        case kTfLogC3:
            return v > 0.1496581379f ? (CsPow10((v - 0.3855369987f) / 0.2471896383f) - 0.052272275f) / 5.5555555556f
                                     : (v - 0.092809357f) / 5.3676547949f;
        case kTfLogC4:
            return v >= 0.f ? (CsExp2((v + 0.295908392682586f) / 0.0647954196341293f) - 64.f) / 2231.82630906769f
                            : v * 0.1135972086f - 0.0180569961199f;
        case kTfSLog3:
            return v >= 0.1673609919f ? CsPow10((v * 1023.f - 420.f) / 261.5f) * 0.19f - 0.01f
                                      : (v * 1023.f - 95.f) / 6774.2484171467f;
        case kTfVLog:
            return v < 0.181f ? (v - 0.125f) / 5.6f : CsPow10((v - 0.598206f) / 0.241514f) - 0.00873f;
        case kTfLog3G10:
            return v < 0.f ? v / 15.1927f - 0.01f : (CsPow10(v / 0.224282f) - 1.f) / 155.975327f - 0.01f;
        case kTfCLog3: {
            float x;
            if (v < 0.097465473f)
                x = -(CsPow10((0.12783901f - v) / 0.36726845f) - 1.f) / 14.98325f;
            else if (v <= 0.15277891f)
                x = (v - 0.12512219f) / 1.9754798f;
            else
                x = (CsPow10((v - 0.12240537f) / 0.36726845f) - 1.f) / 14.98325f;
            return x * 0.9f;
        }
        case kTfCLog2: {
            const float x = v < 0.092864125f ? -(CsPow10((0.092864125f - v) / 0.24136077f) - 1.f) / 87.099375f
                                             : (CsPow10((v - 0.092864125f) / 0.24136077f) - 1.f) / 87.099375f;
            return x * 0.9f;
        }
        case kTfFLog:
            return v < 0.100537775223865f ? (v - 0.092864f) / 8.735631f
                                          : (CsPow10((v - 0.790453f) / 0.344676f) - 0.009468f) / 0.555556f;
        case kTfAppleLog:
            if (v >= 0.208555316f) return CsExp2((v - 0.69336945f) / 0.08550479f) - 0.00964052f;
            return v >= 0.f ? std::sqrt(v / 47.28711236f) - 0.05641088f : -0.05641088f;
        case kTfDaVinci:
            return v <= 0.02740668f ? v / 10.44426855f : CsExp2(v / 0.07329248f - 7.f) - 0.0075f;
        default:
            return v;
    }
}

}  // namespace

float CsDecode(int tf, float v) {
    const float x = CsDecodeCurve(tf, v);
    return x < -65504.f ? -65504.f : (x > 65504.f ? 65504.f : x);
}

void CsGamutMatrix(int from, int to, int adapt, double m[9]) {
    double src[9], dst[9], idst[9];
    RgbToXyz(from, src);
    RgbToXyz(to, dst);
    Inv3(dst, idst);
    const Prim &ps = kPrims[from], &pd = kPrims[to];
    if (adapt != kAdaptNone && (ps.wx != pd.wx || ps.wy != pd.wy)) {
        // von Kries in the cone space of Bradford / CAT02 (OCIO's matrices).
        static constexpr double kBradford[9] = {0.8951, 0.2664, -0.1614, -0.7502, 1.7135,
                                                0.0367, 0.0389, -0.0685, 1.0296};
        static constexpr double kCat02[9] = {0.7328, 0.4296, -0.1624, -0.7036, 1.6975,
                                             0.0061, 0.0030, 0.0136, 0.9834};
        const double* C = adapt == kAdaptCat02 ? kCat02 : kBradford;
        double iC[9], ws[3], wd[3];
        Inv3(C, iC);
        WhiteXyz(ps, ws);
        WhiteXyz(pd, wd);
        double D[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
        for (int i = 0; i < 3; ++i) {
            const double cs = C[i * 3] * ws[0] + C[i * 3 + 1] * ws[1] + C[i * 3 + 2] * ws[2];
            const double cd = C[i * 3] * wd[0] + C[i * 3 + 1] * wd[1] + C[i * 3 + 2] * wd[2];
            D[i * 4] = cd / cs;
        }
        double A[9];
        Mul3(D, C, A);
        Mul3(iC, A, A);
        Mul3(A, src, src);
    }
    Mul3(idst, src, m);
}

}  // namespace mrd
