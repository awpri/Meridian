// T4-04 MRD Chalk — decode + pad + CPU render (gather engine, op 38).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_chalk {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const int d = (int)std::ceil(2.5f * a.p[0] + a.p[22]) + 3;
    *pad_x = d;
    *pad_y = d;
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_chalk_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 38;
    const float ds = aegl::GatherScale(rec);
    const float G = std::max((float)rec.v[kParam_BrushSize] * ds, 2.f);
    a.p[0] = G;
    a.p[1] = std::min(std::max((float)rec.v[kParam_StrokeLength] * ds, 1.f), 2.f * G);
    a.p[2] = std::min(std::max((float)rec.v[kParam_StrokeWidth] * ds, 1.f), G);
    a.p[3] = (float)(rec.v[kParam_Jitter] / 100.0);
    a.i[1] = std::min(std::max((int)rec.v[kParam_Direction] - 1, 0), 2);
    a.p[5] = (float)(rec.v[kParam_Angle] * 0.017453292519943295);
    a.p[6] = (float)(rec.v[kParam_AngleVariation] * 0.017453292519943295);
    const double det = rec.v[kParam_Detail] / 100.0;
    a.p[7] = det > 0.0 ? (float)(0.02 + (1.0 - det) * 0.3) : 0.f;
    a.p[8] = (float)(rec.v[kParam_Bristles] / 100.0);
    a.p[9] = std::max((float)rec.v[kParam_BristleDensity], 0.5f);
    a.p[10] = (float)(rec.v[kParam_ColorVariation] / 100.0);
    a.p[21] = (float)(rec.v[kParam_Mix] / 100.0);
    a.p[22] = std::max(0.25f * G, 1.f);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    for (int c = 0; c < 3; ++c) a.p[15 + c] = rec.col[kParam_PaperColor][c];
    a.p[18] = (float)(rec.v[kParam_PaperShow] / 100.0);
    a.p[13] = (float)(rec.v[kParam_PaperGrain] / 100.0);
    a.p[14] = (float)(rec.v[kParam_Pressure] / 100.0);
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

}  // namespace fx_chalk
