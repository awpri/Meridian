// T6-13 MRD Grunge — decode + pad + CPU render (gather engine, op 29).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_grunge {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_grunge_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 29;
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
    a.p[0] = std::max((float)rec.v[kParam_StainSize], 4.f);
    a.p[1] = (float)(rec.v[kParam_Stains] / 100.0);
    a.p[2] = (float)(1.0 - rec.v[kParam_StainCoverage] / 100.0);
    a.p[3] = std::max((float)(rec.v[kParam_StainSoftness] / 100.0), 1e-3f);
    for (int c = 0; c < 3; ++c) a.p[4 + c] = rec.col[kParam_StainColor][c];
    a.p[7] = std::max((float)rec.v[kParam_GrimeSize], 4.f);
    a.p[8] = (float)(rec.v[kParam_Grime] / 100.0);
    a.p[11] = std::max((float)rec.v[kParam_FleckSize], 0.2f);
    a.p[9] = std::max(a.p[11] * 20.f, 8.f);
    a.p[10] = (float)(rec.v[kParam_FleckDensity] / 100.0);
    a.p[12] = (float)(rec.v[kParam_Flecks] / 100.0);
    a.p[13] = 60.f;
    a.p[14] = (float)(rec.v[kParam_ScratchDensity] / 100.0);
    a.p[15] = std::max((float)rec.v[kParam_ScratchWidth], 0.2f);
    a.p[16] = (float)(rec.v[kParam_Scratches] / 100.0);
    a.p[17] = aa;
    a.i[0] = (int)(rec.v[kParam_Detail] + 0.5);
    a.salt = seed;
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

}  // namespace fx_grunge
