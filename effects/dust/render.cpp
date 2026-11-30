// T6-12 MRD Dust — decode + pad + CPU render (gather engine, op 27).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_dust {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_dust_gen;
    return rec.v[kParam_DriftSpeed] != 0.0 || (rec.v[kParam_Flicker] != 0.0 && rec.v[kParam_FlickerRate] != 0.0) || rec.v[kParam_ChangeEveryFrame] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_dust_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 27;
    // Full-res layer size (the geometry is frame-relative).
    float lwf = (float)rec.ref_width, lhf = (float)rec.ref_height;
    if (lwf < 1.f || lhf < 1.f) {
        lwf = (float)(rec.in_rect.right - rec.in_rect.left) / std::max(rec.dsx, 1e-3f);
        lhf = (float)(rec.in_rect.bottom - rec.in_rect.top) / std::max(rec.dsy, 1e-3f);
    }
    const float aa = 0.7f * 0.5f * (1.f / std::max(rec.dsx, 1e-3f) + 1.f / std::max(rec.dsy, 1e-3f));
    (void)lwf;
    (void)lhf;
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    (void)fkey;
    (void)seed;
    a.p[0] = std::max((float)rec.v[kParam_CellSize], 8.f);
    a.p[1] = (float)(rec.v[kParam_Density] / 100.0);
    // Specks and hairs stay within a cell so the 3x3 cell search finds them.
    a.p[2] = std::min(std::max((float)rec.v[kParam_SpeckSize], 0.2f), 0.45f * a.p[0]);
    a.p[3] = (float)(rec.v[kParam_Hairs] / 100.0);
    a.p[4] = std::min(std::max((float)rec.v[kParam_HairLength], 1.f), 0.9f * a.p[0]);
    const double da = rec.v[kParam_DriftAngle] * 0.017453292519943295;
    const double dd = rec.v[kParam_DriftSpeed] * rec.time_sec;
    a.p[5] = (float)(std::sin(da) * dd);
    a.p[6] = (float)(-std::cos(da) * dd);
    a.p[7] = (float)(rec.v[kParam_Flicker] / 100.0);
    a.p[8] = (float)(rec.time_sec * rec.v[kParam_FlickerRate]);
    a.p[9] = aa;
    a.p[10] = (float)(rec.v[kParam_Opacity] / 100.0);
    a.i[0] = (int)rec.v[kParam_Tone];
    for (int c = 0; c < 3; ++c) {
        a.p[11 + c] = rec.col[kParam_DarkColor][c];
        a.p[14 + c] = rec.col[kParam_LightColor][c];
    }
    a.p[17] = (float)(rec.v[kParam_ColorVariation] / 100.0);
    a.salt = rec.v[kParam_ChangeEveryFrame] != 0.0 ? seed + (uint32_t)fkey * 7919u : seed;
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_dust
