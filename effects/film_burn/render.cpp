// T6-06 MRD Film Burn — decode + pad + CPU render (gather engine, op 30).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_film_burn {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe&) { return true; }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_film_burn_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 30;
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
    a.p[0] = lwf;
    a.p[1] = lhf;
    a.i[0] = (int)rec.v[kParam_Sides];
    a.p[2] = std::max((float)(rec.v[kParam_BleedWidth] / 100.0) * lwf, 1.f);
    a.p[3] = (float)(rec.v[kParam_BleedIntensity] / 100.0);
    for (int c = 0; c < 3; ++c) {
        a.p[4 + c] = rec.col[kParam_HotColor][c];
        a.p[7 + c] = rec.col[kParam_OuterColor][c];
    }
    a.p[10] = std::max((float)rec.v[kParam_BleedNoiseSize], 4.f);
    a.p[11] = (float)(rec.time_sec * rec.v[kParam_BleedSpeed]);
    a.p[12] = (float)rec.v[kParam_SprocketMargin];
    a.p[13] = std::min((float)rec.v[kParam_HoleWidth], 0.9f * std::max(a.p[12], 1.f));
    a.p[15] = std::max((float)rec.v[kParam_HolePitch], 4.f);
    a.p[14] = std::min((float)rec.v[kParam_HoleHeight], 0.9f * a.p[15]);
    a.p[16] = (float)(rec.v[kParam_RollSpeed] * rec.time_sec);
    a.p[17] = aa;
    a.p[18] = (float)(rec.v[kParam_SpeckDensity] / 100.0);
    a.p[19] = std::min(std::max((float)rec.v[kParam_SpeckSize], 0.2f), 25.f);
    a.p[20] = (float)(rec.v[kParam_Specks] / 100.0);
    a.p[21] = (float)(rec.v[kParam_Grain] / 100.0);
    a.salt = seed + (uint32_t)fkey * 7919u;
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

}  // namespace fx_film_burn
