// T2-10 MRD Glare — decode + pad + CPU render (gather engine, op 9).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "aegl/warp_effect.h"

namespace fx_glare {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const float reach = std::max((float)a.i[1] * a.p[0], a.i[2] > 0 ? a.p[11] * (1.f + a.p[13]) : 0.f);
    *pad_x = (int)std::ceil(reach) + 2;
    *pad_y = (int)std::ceil(reach) + 2;
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_glare_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 9;
    // Half-pixel steps along each ray: the max-hit per ray stays >= 3/4 of a
    // point light's value wherever the point falls (no dotted streaks).
    const float len = (float)rec.v[kParam_Length] * aegl::GatherScale(rec);
    const int m = std::min(std::max((int)std::ceil(2.f * len), 1), 2048);  // step <= 0.5 px
    a.p[0] = len / (float)m;
    a.i[1] = m;
    a.i[0] = std::min(std::max((int)(rec.v[kParam_Points] + 0.5), 2), 16);
    a.p[1] = (float)(rec.v[kParam_Rotation] * 0.017453292519943295);
    a.p[2] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.p[3] = (float)(rec.v[kParam_Knee] / 100.0);
    a.p[4] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.p[5] = (float)std::max(rec.v[kParam_Taper], 0.1);
    a.i[3] = (int)rec.v[kParam_StreakColor] == 2 ? 2 : 1;
    a.p[6] = rec.col[kParam_Tint][0];
    a.p[7] = rec.col[kParam_Tint][1];
    a.p[8] = rec.col[kParam_Tint][2];
    a.p[9] = 1.f;
    a.p[10] = 0.f;
    // Halo ring: ~1 px between angular samples so no point light slips through.
    const float hr = (float)rec.v[kParam_HaloRadius] * aegl::GatherScale(rec);
    a.p[11] = hr;
    a.p[12] = (float)(rec.v[kParam_HaloStrength] / 100.0);
    a.p[13] = (float)(rec.v[kParam_HaloDispersion] / 100.0);
    a.i[2] = hr > 0.5f && a.p[12] > 0.f ? std::min(std::max((int)std::ceil(6.2831853f * hr), 16), 2048) : 0;
    a.p[15] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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
        nullptr,  // light spreads past the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_glare
