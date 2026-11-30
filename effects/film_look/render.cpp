// T6-04 MRD Film Look — decode + pad + CPU render (gather engine, op 35).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_film_look {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const int d = (a.p[4] > 0.f || a.p[5] > 0.f) ? (int)std::ceil(a.p[3]) + 2 : 0;
    *pad_x = d;
    *pad_y = d;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_film_look_gen;
    return rec.v[kParam_Grain] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_film_look_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 35;
    float lwf = (float)rec.ref_width, lhf = (float)rec.ref_height;
    if (lwf < 1.f || lhf < 1.f) {
        lwf = (float)(rec.in_rect.right - rec.in_rect.left) / std::max(rec.dsx, 1e-3f);
        lhf = (float)(rec.in_rect.bottom - rec.in_rect.top) / std::max(rec.dsy, 1e-3f);
    }
    const float ds = aegl::GatherScale(rec);
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    a.p[0] = lwf;
    a.p[1] = lhf;
    a.p[3] = std::min(std::max((float)rec.v[kParam_SoftRadius], 0.f) * ds, 24.f);
    a.p[4] = (float)(rec.v[kParam_Softness] / 100.0);
    a.p[5] = (float)(rec.v[kParam_Halation] / 100.0);
    a.p[6] = (float)(rec.v[kParam_HalationThreshold] / 100.0);
    for (int c = 0; c < 3; ++c) {
        a.p[7 + c] = rec.col[kParam_HalationColor][c];
        a.p[20 + c] = rec.col[kParam_FadeColor][c];
    }
    a.p[10] = (float)std::pow(2.0, rec.v[kParam_Exposure]);
    a.p[11] = std::max((float)(rec.v[kParam_Contrast] / 100.0), 0.05f);
    a.p[12] = 0.4f;
    a.p[13] = (float)(rec.v[kParam_Toe] / 100.0);
    a.p[14] = std::max((float)(rec.v[kParam_Shoulder] / 100.0), 0.f);
    a.p[15] = (float)(rec.v[kParam_Saturation] / 100.0);
    const float tk = (float)(rec.v[kParam_Temperature] / 100.0), tm = (float)(rec.v[kParam_Tint] / 100.0);
    a.p[16] = 1.f + 0.12f * tk;
    a.p[17] = 1.f - 0.1f * tm;
    a.p[18] = 1.f - 0.12f * tk;
    a.p[19] = (float)(rec.v[kParam_Fade] / 100.0);
    a.p[23] = (float)(rec.v[kParam_Vignette] / 100.0);
    a.p[24] = (float)(rec.v[kParam_VignetteSize] / 100.0);
    a.p[25] = std::max((float)(rec.v[kParam_VignetteSoftness] / 100.0), 0.01f);
    a.p[26] = (float)(rec.v[kParam_Grain] / 100.0) * 0.5f;
    a.p[27] = std::max((float)rec.v[kParam_GrainSize], 0.5f);
    a.p[28] = (float)(rec.v[kParam_Strength] / 100.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973) + (uint32_t)fkey * 7919u;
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

}  // namespace fx_film_look
