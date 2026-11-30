// T2-26 MRD Flashbulbs — decode + pad + CPU render (gather engine, op 22).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_flashbulbs {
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
    using namespace fx_flashbulbs_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 22;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    const double rate = std::max(rec.v[kParam_Rate], 0.01);
    const double dur = std::max(rec.v[kParam_Duration], 0.001);
    const double prob = rec.v[kParam_Probability] / 100.0;
    const float diag = std::sqrt(lw * lw + lh * lh);
    const float aw = (float)(rec.v[kParam_AreaWidth] / 100.0) * lw, ah = (float)(rec.v[kParam_AreaHeight] / 100.0) * lh;
    // Time is cut into slots of 1/rate; slot j flashes (probability) at a
    // hashed instant inside it. Walk back from the current slot, newest
    // first, keeping the (at most six) flashes still visible.
    const int64_t jn = (int64_t)std::floor(rec.time_sec * rate);
    int n = 0;
    float live = 0.f;
    for (int64_t j = jn; j > jn - 64 && n < 6; --j) {
        const uint32_t uj = (uint32_t)j;
        if (mrd::Hash01(uj, seed, 0x3C6EF372u) >= prob) continue;
        const double age = rec.time_sec - ((double)j + mrd::Hash01(uj, seed, 0x2C1B3C6Du)) / rate;
        if (age < 0.0) continue;
        const float sv = (float)std::exp(-age / dur);
        if (sv < 1e-3f) break;  // older slots are older still
        a.p[4 * n] = (float)rec.v[kParam_AreaCenter] + (mrd::Hash01(uj, seed, 0x297A2D39u) - 0.5f) * aw;
        a.p[4 * n + 1] = (float)rec.v2[kParam_AreaCenter] + (mrd::Hash01(uj, seed, 0x5851F42Du) - 0.5f) * ah;
        a.p[4 * n + 2] = std::max((float)(rec.v[kParam_Size] / 100.0) * diag * (0.6f + 0.8f * mrd::Hash01(uj, seed, 0x68E31DA4u)), 0.5f);
        a.p[4 * n + 3] = (float)(rec.v[kParam_Strength] / 100.0) * sv;
        live += sv;
        ++n;
    }
    a.i[0] = n;
    a.p[24] = (float)(rec.v[kParam_Pop] / 100.0) * std::min(live, 4.f);
    a.p[25] = rec.col[kParam_Color][0];
    a.p[26] = rec.col[kParam_Color][1];
    a.p[27] = rec.col[kParam_Color][2];
    a.p[28] = (float)(rec.v[kParam_Core] / 100.0);
    a.p[29] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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

}  // namespace fx_flashbulbs
