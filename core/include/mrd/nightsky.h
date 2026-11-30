// mrd_core: the night sky — the catalog's NightSky: the real stars (the Yale
// Bright Star Catalogue to V 6.0, core/kernels/mrd_stars_table.h) as seen from
// a latitude / longitude at a local date and time, through a camera.
//
// Host (double; Meeus, Astronomical Algorithms): the Julian day of the UT
// instant, Greenwich mean sidereal time (IAU 1982) + longitude = local
// sidereal time, IAU 1976 precession from J2000 to the date, the local
// East / North / Up frame, then the camera (azimuth from North through East,
// altitude, roll) compose into one rotation M (J2000 unit vector -> camera:
// x right, y up, z forward) and the altitude row U (J2000 -> sin altitude).
//
// Per star (device-identical statements): the catalog's RA / Dec -> unit
// vector -> camera -> image (perspective: focal x tan; fisheye: equidistant,
// focal x angle); airmass 1 / max(sin alt, 0.05) dims it by Extinction
// magnitudes per airmass; flux F = 10^(-0.4 (V - 1)) shown as sqrt(F)
// (compressed, so faint stars stay visible), faded out over the last 0.5
// magnitude before the limit; size sigma x (0.7 + 0.3 min(sqrt F, 4)); a
// smooth per-star twinkle (value noise in time, stronger low in the sky);
// color from its temperature (a blackbody fit), mixed toward white.
// Per pixel: the pixel's direction -> J2000 RA / Dec -> the sky cells within
// the brightest star's reach (4-degree declination bands, RA cells of about 4
// degrees; each cell's stars brightest first, so the scan stops at the
// limit) -> sum of windowed Gaussians exp(-d^2 / 2 sigma^2) (1 - d^2 / R^2)^2,
// R = 3 sigma (exactly 0 beyond R: any extra cell adds exact zeros, so the
// sum never depends on the ROI). No scratch worlds, no overflow.
// Background: Over Layer (the stars as light over the layer) or Sky (sky
// color + a horizon glow exp(-alt / height), the ground below the horizon).
// Device mirror: core/kernels/mrd_nightsky_device.h.
#pragma once

#include <cstdint>

#include "mrd/image.h"

namespace mrd {

// Astronomy (double). Julian day of a UT calendar instant (day with fraction).
double SkyJulianDay(int year, int month, double day);
// Greenwich mean sidereal time (degrees, [0, 360)).
double SkyGmstDeg(double jd);
// Rotation taking J2000 equatorial unit vectors to the mean equator and
// equinox of `jd` (row-major, acting on column vectors).
void SkyPrecessionMatrix(double jd, double P[9]);
// Equatorial of date -> East / North / Up at latitude `lat`, local sidereal time `lst` (degrees).
void SkyHorizonMatrix(double lat_deg, double lst_deg, double H[9]);

struct SkyView {
    double lat = 40.7128, lon = -74.006;  // degrees (east positive)
    double utc_offset = -5.0;             // hours (local = UT + offset)
    int year = 2026, month = 6;
    double day = 21.0, hour = 22.0, minute = 0.0;
    double az = 180.0, alt = 30.0, roll = 0.0;  // view center (degrees; azimuth from North through East)
    double fov = 90.0;                    // across the layer width (degrees)
    int fisheye = 0;
    double width_px = 1920.0;             // layer width (render px)
    double cx = 960.0, cy = 540.0;        // view center (layer render px)
};

struct SkyArgs {
    float M[9] = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f};  // J2000 -> camera
    float U[3] = {0.f, 0.f, 1.f};    // J2000 -> sin(altitude)
    float upc[3] = {0.f, 1.f, 0.f};  // camera direction -> sin(altitude) (M U^T)
    int fisheye = 0;
    float focal = 100.f;             // render px per unit tan / per radian
    float cx = 0.f, cy = 0.f;        // view center (layer render px)
    float reach = 0.f;               // angular search radius (rad)
    float mag_limit = 5.f, brightness = 1.f, size = 1.5f;  // size: sigma (render px)
    float color = 0.7f, twinkle = 0.f, tau = 0.f, extinction = 0.25f;
    uint32_t salt = 0;
    int hide = 1;                    // stars below the horizon hidden (and the ground drawn in Sky mode)
    int mode = 2;                    // 1 over the layer, 2 sky
    float sky[3] = {0.012f, 0.024f, 0.06f};
    float glow[3] = {0.24f, 0.18f, 0.12f};
    float glow_amount = 0.4f, glow_height = 0.26f;  // height: radians of altitude
    float ground[3] = {0.02f, 0.02f, 0.02f};
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;        // src coord of dst(0,0)
};

// M, U, upc, focal, center and the search reach (from args.size) for a view.
void SkySetup(const SkyView& v, SkyArgs* a);

// A catalog star as the render sees it (amp 0: not drawn).
struct SkyStar {
    float x = 0.f, y = 0.f, amp = 0.f, sigma = 1.f, r = 1.f, g = 1.f, b = 1.f;
};
SkyStar SkyStarAt(const SkyArgs& a, int index);

// The pixel at layer render coords (lx, ly) over `src`; `stars` = SkyStarAt
// for every catalog index (the CPU evaluates each once per render).
F4 SkyPixel(const SkyArgs& a, const SkyStar* stars, float lx, float ly, const F4& src);

template <class P>
void SkyRender(const ConstView<P>& src, const View<P>& dst, const SkyArgs& a);

// The catalog (for tests and tools): star count, and a star's J2000 RA / Dec
// (radians) and V magnitude as decoded by the renderer.
int SkyStarCount();
void SkyStarCatalog(int index, float* ra, float* dec, float* vmag);

}  // namespace mrd
