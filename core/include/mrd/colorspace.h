// mrd_core: built-in color spaces — the catalog's OCIOTransform without an
// external OpenColorIO config (RISKS R9). A color space = a gamut (RGB
// primaries + white) and a transfer function (camera log / display curve /
// linear). Every constant is the vendor's / OCIO's own (cross-checked against
// OpenColorIO's builtin transforms and colour-science):
//   - gamut matrices: RGB -> XYZ from the primaries' chromaticities (white at
//     Y = 1), von Kries adaptation between different whites with the Bradford
//     or CAT02 cone matrix (OCIO's build_conversion_matrix; skipped when the
//     whites are equal), composed in double on the host into one 3x3;
//   - transfer functions per channel in float (CsEncode: linear -> code,
//     CsDecode: code -> linear). Display curves (sRGB, gammas, PQ, HLG) are
//     mirrored about 0; camera logs keep their own linear toe (Canon Log 2/3
//     mirror their log; Apple Log floors at its R_0; ACEScc at 2^-16). PQ:
//     linear 1.0 = 100 nits (OCIO's nits / 100); HLG: OCIO's scene-linear
//     scale (E_MAX 3: 0.25 -> 0.5). Canon Log 2/3 include Canon's 0.9
//     reflectance-to-linear factor, as OCIO does.
// Device mirror: core/kernels/mrd_colorspace_device.h (MrdCsEncode /
// MrdCsDecode — same statements, same order, same float literals).
#pragma once

namespace mrd {

enum CsTransfer : int {
    kTfLinear = 0,
    kTfSrgb = 1,        // IEC 61966-2-1 piecewise
    kTfGamma22 = 2,
    kTfGamma24 = 3,     // BT.1886
    kTfGamma26 = 4,     // DCI
    kTfPq = 5,          // SMPTE ST 2084 (1.0 = 100 nits)
    kTfHlg = 6,         // BT.2100 HLG OETF (OCIO scale)
    kTfAcescct = 7,
    kTfAcescc = 8,
    kTfLogC3 = 9,       // ARRI LogC3 EI 800
    kTfLogC4 = 10,
    kTfSLog3 = 11,
    kTfVLog = 12,
    kTfLog3G10 = 13,
    kTfCLog3 = 14,
    kTfCLog2 = 15,
    kTfFLog = 16,
    kTfAppleLog = 17,
    kTfDaVinci = 18,    // DaVinci Intermediate
    kTfCount = 19
};

enum CsGamut : int {
    kGamutRec709 = 0,   // = sRGB
    kGamutRec2020 = 1,  // also F-Gamut, Apple Log's gamut
    kGamutP3D65 = 2,
    kGamutDciP3 = 3,    // DCI white
    kGamutAp0 = 4,      // ACES2065-1 (ACES white)
    kGamutAp1 = 5,      // ACEScg / cct / cc
    kGamutAwg3 = 6,
    kGamutAwg4 = 7,
    kGamutSGamut3 = 8,
    kGamutSGamut3Cine = 9,
    kGamutVGamut = 10,
    kGamutRedWide = 11,
    kGamutCinema = 12,
    kGamutDaVinciWide = 13,
    kGamutXyzD65 = 14,  // CIE XYZ itself, D65 white
    kGamutCount = 15
};

enum CsAdapt : int { kAdaptBradford = 1, kAdaptCat02 = 2, kAdaptNone = 3 };

struct CsSpace {
    int gamut, transfer;
};

// The named spaces, in the order of the MRD Color Space / LUT popups
// (item i + 1 is kCsSpaces[i]).
inline constexpr int kCsSpaceCount = 28;
constexpr CsSpace kCsSpaces[kCsSpaceCount] = {  // internal linkage: no weak symbol
    {kGamutRec709, kTfLinear},       // Linear sRGB / Rec.709
    {kGamutRec709, kTfSrgb},         // sRGB
    {kGamutRec709, kTfGamma24},      // Rec.709 (Gamma 2.4)
    {kGamutRec709, kTfGamma22},      // Rec.709 (Gamma 2.2)
    {kGamutRec2020, kTfLinear},      // Linear Rec.2020
    {kGamutRec2020, kTfGamma24},     // Rec.2020 (Gamma 2.4)
    {kGamutRec2020, kTfPq},          // Rec.2100 PQ
    {kGamutRec2020, kTfHlg},         // Rec.2100 HLG
    {kGamutP3D65, kTfLinear},        // Linear P3-D65
    {kGamutP3D65, kTfSrgb},          // Display P3
    {kGamutP3D65, kTfGamma26},       // P3-D65 (Gamma 2.6)
    {kGamutDciP3, kTfGamma26},       // DCI-P3 (Gamma 2.6)
    {kGamutAp0, kTfLinear},          // ACES2065-1
    {kGamutAp1, kTfLinear},          // ACEScg
    {kGamutAp1, kTfAcescct},         // ACEScct
    {kGamutAp1, kTfAcescc},          // ACEScc
    {kGamutAwg3, kTfLogC3},          // ARRI LogC3 (EI 800) / AWG3
    {kGamutAwg4, kTfLogC4},          // ARRI LogC4 / AWG4
    {kGamutSGamut3, kTfSLog3},       // Sony S-Log3 / S-Gamut3
    {kGamutSGamut3Cine, kTfSLog3},   // Sony S-Log3 / S-Gamut3.Cine
    {kGamutVGamut, kTfVLog},         // Panasonic V-Log / V-Gamut
    {kGamutRedWide, kTfLog3G10},     // RED Log3G10 / REDWideGamutRGB
    {kGamutCinema, kTfCLog3},        // Canon Log 3 / Cinema Gamut
    {kGamutCinema, kTfCLog2},        // Canon Log 2 / Cinema Gamut
    {kGamutRec2020, kTfFLog},        // Fujifilm F-Log / F-Gamut
    {kGamutRec2020, kTfAppleLog},    // Apple Log / Rec.2020
    {kGamutDaVinciWide, kTfDaVinci}, // DaVinci Intermediate / DaVinci WG
    {kGamutXyzD65, kTfLinear},       // CIE XYZ (D65)
};

// Code value -> linear (clamped to the half-float range, +-65504 as ACES
// does, so a stray code value never overflows), and linear -> code value,
// under transfer tf.
float CsDecode(int tf, float v);
float CsEncode(int tf, float v);

// Row-major 3x3 taking linear RGB in gamut `from` to linear RGB in gamut
// `to`, adapting the white with `adapt` (CsAdapt) when the whites differ.
void CsGamutMatrix(int from, int to, int adapt, double m[9]);

}  // namespace mrd
