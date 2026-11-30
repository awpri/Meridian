// T2-33 MRD Night Sky — decode + CPU render (night-sky engine, mrd/nightsky.h;
// the catalog's NightSky: the real stars for a place and time).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/nightsky_effect.h"
#include "effect_gen.h"

namespace fx_night_sky {
namespace {

struct City {
    double lat, lon, utc;
};
// Location popup items 2.. (standard time; no daylight saving).
constexpr City kCities[] = {
    {40.7128, -74.0060, -5.0},  // New York,
    {34.0522, -118.2437, -8.0},  // Los Angeles,
    {41.8781, -87.6298, -6.0},  // Chicago,
    {43.6532, -79.3832, -5.0},  // Toronto,
    {19.4326, -99.1332, -6.0},  // Mexico City,
    {-22.9068, -43.1729, -3.0},  // Rio de Janeiro,
    {-34.6037, -58.3816, -3.0},  // Buenos Aires,
    {51.5074, -0.1278, 0.0},  // London,
    {48.8566, 2.3522, 1.0},  // Paris,
    {52.5200, 13.4050, 1.0},  // Berlin,
    {55.7558, 37.6173, 3.0},  // Moscow,
    {30.0444, 31.2357, 2.0},  // Cairo,
    {-33.9249, 18.4241, 2.0},  // Cape Town,
    {25.2048, 55.2708, 4.0},  // Dubai,
    {19.0760, 72.8777, 5.5},  // Mumbai,
    {39.9042, 116.4074, 8.0},  // Beijing,
    {35.6762, 139.6503, 9.0},  // Tokyo,
    {-33.8688, 151.2093, 10.0},  // Sydney,
    {-36.8485, 174.7633, 12.0},  // Auckland,
    {21.3069, -157.8583, -10.0},  // Honolulu,
    {64.1466, -21.9426, 0.0},  // Reykjavik
};
constexpr int kCityCount = (int)(sizeof(kCities) / sizeof(kCities[0]));

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_night_sky_gen;
    return rec.v[kParam_Twinkle] != 0.0 && rec.v[kParam_TwinkleSpeed] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunSkyCpu(ctx, Decode(rec));
}

}  // namespace

mrd::SkyArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_night_sky_gen;
    mrd::SkyArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    double lw = (double)rec.ref_width * rec.dsx, lh = (double)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.0 || lh < 1.0) {
        lw = (double)(rec.in_rect.right - rec.in_rect.left);
        lh = (double)(rec.in_rect.bottom - rec.in_rect.top);
    }
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    a.mag_limit = (float)rec.v[kParam_MagnitudeLimit];
    a.brightness = (float)(std::max(rec.v[kParam_Brightness], 0.0) / 100.0);
    a.size = (float)(std::max(rec.v[kParam_StarSize], 0.05) * ds);
    a.color = (float)(rec.v[kParam_StarColor] / 100.0);
    a.twinkle = (float)(rec.v[kParam_Twinkle] / 100.0);
    a.tau = (float)(rec.time_sec * std::max(rec.v[kParam_TwinkleSpeed], 0.0));
    a.extinction = (float)std::max(rec.v[kParam_Extinction], 0.0);
    a.salt = 0x5EEDu;
    a.hide = rec.v[kParam_HideBelowHorizon] != 0.0 ? 1 : 0;
    a.mode = (int)rec.v[kParam_Mode] == 1 ? 1 : 2;
    for (int k = 0; k < 3; ++k) {
        a.sky[k] = rec.col[kParam_SkyColor][k];
        a.glow[k] = rec.col[kParam_GlowColor][k];
        a.ground[k] = rec.col[kParam_GroundColor][k];
    }
    a.glow_amount = (float)(rec.v[kParam_GlowAmount] / 100.0);
    a.glow_height = (float)(std::max(rec.v[kParam_GlowHeight], 0.1) * 3.14159265358979323846 / 180.0);

    mrd::SkyView v;
    const int loc = (int)rec.v[kParam_Location] - 2;  // popup 1 = Custom
    if (loc >= 0 && loc < kCityCount) {
        v.lat = kCities[loc].lat;
        v.lon = kCities[loc].lon;
        v.utc_offset = kCities[loc].utc;
    } else {
        v.lat = rec.v[kParam_Latitude];
        v.lon = rec.v[kParam_Longitude];
        v.utc_offset = rec.v[kParam_UtcOffset];
    }
    v.year = (int)std::lround(rec.v[kParam_Year]);
    v.month = std::min(std::max((int)std::lround(rec.v[kParam_Month]), 1), 12);
    v.day = rec.v[kParam_Day];
    v.hour = rec.v[kParam_Hour];
    v.minute = rec.v[kParam_Minute];
    v.az = rec.v[kParam_ViewAzimuth];
    v.alt = rec.v[kParam_ViewAltitude];
    v.roll = rec.v[kParam_ViewRoll];
    v.fov = std::min(std::max(rec.v[kParam_FieldOfView], 0.5), 180.0);
    v.fisheye = (int)rec.v[kParam_Projection] == 2 ? 1 : 0;
    v.width_px = lw;
    v.cx = 0.5 * lw;
    v.cy = 0.5 * lh;
    mrd::SkySetup(v, &a);
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,      // clip_output_to_input
        TimeVarying,  // time_varying (twinkle)
    };
    return h;
}

}  // namespace fx_night_sky
