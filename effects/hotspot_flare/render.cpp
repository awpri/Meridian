// T2-17 MRD Hotspot Flare — decode + pad + CPU render (hotspot finder + gather op 15).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "aegl/hotspot_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_hotspot_flare {
namespace {

// Global pad: the hotspot search sees the whole layer whatever the ROI.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTrackedGatherCpu(ctx, Decode(rec), DecodeTrack(rec));
}

}  // namespace

aegl::HotspotTrack DecodeTrack(const aegl::Recipe& rec) {
    using namespace fx_hotspot_flare_gen;
    aegl::HotspotTrack t;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    t.h.lw = std::max((int)lw, 1);
    t.h.lh = std::max((int)lh, 1);
    const int acc = (int)rec.v[kParam_Accuracy];
    t.h.gx = acc == 1 ? 16 : (acc == 3 ? mrd::kHotspotMaxGrid : 32);
    t.h.gy = acc == 1 ? 12 : (acc == 3 ? 36 : 24);
    const float ds = aegl::GatherScale(rec);
    t.h.box = std::min(std::max((int)std::lround(std::max(rec.v[kParam_SpotSize], 0.0) * ds * 0.5), 0),
                       mrd::kHotspotMaxBox);
    t.off_x = (float)(rec.v[kParam_TrackOffsetX] * rec.dsx);
    t.off_y = (float)(rec.v[kParam_TrackOffsetY] * rec.dsy);
    t.min_b = (float)(rec.v[kParam_MinBrightness] / 100.0);
    t.flares = std::min(std::max((int)std::lround(rec.v[kParam_Flares]), 1), mrd::kHotspotMaxSpots);
    t.sep = std::max((int)std::ceil(std::max(rec.v[kParam_Separation], 0.0) / 100.0 * t.h.gx), 0);
    return t;
}

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_hotspot_flare_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 15;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    a.p[2] = (float)rec.v[kParam_FlareCenter];
    a.p[3] = (float)rec.v2[kParam_FlareCenter];
    a.p[4] = (float)(rec.v[kParam_Brightness] / 100.0);
    a.p[5] = std::max((float)(rec.v[kParam_Scale] / 100.0) * 0.1f * std::sqrt(lw * lw + lh * lh), 0.5f);
    a.p[6] = rec.col[kParam_Tint][0];
    a.p[7] = rec.col[kParam_Tint][1];
    a.p[8] = rec.col[kParam_Tint][2];
    a.p[9] = std::max((float)rec.v[kParam_GlowSize], 1e-3f);
    a.p[10] = (float)(rec.v[kParam_GlowIntensity] / 100.0);
    a.p[11] = std::max((float)rec.v[kParam_StreakLength], 1e-3f);
    a.p[12] = std::max((float)rec.v[kParam_StreakThickness], 1e-4f);
    a.p[13] = (float)(rec.v[kParam_StreakIntensity] / 100.0);
    a.p[14] = (float)(rec.v[kParam_StreakAngle] * 0.017453292519943295);
    a.p[15] = (float)std::floor(rec.v[kParam_RayCount] + 0.5);
    a.p[16] = (float)(rec.v[kParam_RayIntensity] / 100.0);
    a.p[17] = std::max((float)rec.v[kParam_RayLength], 1e-3f);
    a.p[18] = (float)(rec.v[kParam_RayRotation] * 0.017453292519943295);
    a.p[19] = (float)rec.v[kParam_HaloRadius];
    a.p[20] = std::max((float)rec.v[kParam_HaloWidth], 1e-4f);
    a.p[21] = (float)(rec.v[kParam_HaloIntensity] / 100.0);
    a.p[22] = (float)(rec.v[kParam_HaloDispersion] / 100.0);
    a.i[0] = (int)(rec.v[kParam_GhostCount] + 0.5);
    a.p[23] = (float)(rec.v[kParam_GhostIntensity] / 100.0);
    a.p[24] = (float)rec.v[kParam_GhostSize];
    a.p[25] = (float)(rec.v[kParam_GhostSpread] / 100.0);
    a.i[1] = (int)(rec.v[kParam_GhostIris] + 0.5);
    a.p[26] = std::min(std::max((float)(rec.v[kParam_GhostSoftness] / 100.0), 0.f), 1.f);
    a.p[27] = (float)(rec.v[kParam_GhostRotation] * 0.017453292519943295);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_GhostSeed] * 9973);
    a.p[28] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        aegl::WarpClip,  // the flare stays on the layer (global pad for the search)
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_hotspot_flare
