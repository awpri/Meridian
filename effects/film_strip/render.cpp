// T6-05 MRD Film Strip — decode + pad + CPU render (gather engine, op 28).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"
#include "aegl/warp_effect.h"

namespace fx_film_strip {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);  // the roll reads a whole frame away
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_film_strip_gen;
    return rec.v[kParam_RollSpeed] != 0.0 || rec.v[kParam_GateWeave] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_film_strip_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 28;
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
    a.p[2] = (float)(rec.v[kParam_Margin] / 100.0) * lwf;
    a.p[3] = std::min((float)rec.v[kParam_HoleWidth], 0.9f * std::max(a.p[2], 1.f));
    a.p[5] = (lhf + (float)rec.v[kParam_FrameLineHeight]) / std::max((float)std::floor(rec.v[kParam_HolesPerFrame] + 0.5), 1.f);
    a.p[4] = std::min((float)rec.v[kParam_HoleHeight], 0.9f * a.p[5]);
    a.p[6] = (float)(rec.v[kParam_CornerRadius] / 100.0) * std::min(a.p[3], a.p[4]);
    a.p[8] = rec.v[kParam_FrameLine] != 0.0 ? (float)rec.v[kParam_FrameLineHeight] : 0.f;
    a.i[1] = a.p[8] > 0.f ? 1 : 0;
    a.p[7] = (float)((rec.v[kParam_Roll] + rec.v[kParam_RollSpeed] * rec.time_sec) * (lhf + a.p[8]));
    const float wv = (float)rec.v[kParam_GateWeave];
    a.p[9] = wv * (2.f * mrd::Hash01((uint32_t)fkey, seed, 0x2C1B3C6Du) - 1.f);
    a.p[10] = wv * (2.f * mrd::Hash01((uint32_t)fkey, seed, 0x297A2D39u) - 1.f);
    for (int c = 0; c < 3; ++c) {
        a.p[11 + c] = rec.col[kParam_FilmBase][c];
        a.p[14 + c] = rec.col[kParam_HoleColor][c];
    }
    a.i[0] = (int)rec.v[kParam_Holes];
    a.p[17] = aa;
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

}  // namespace fx_film_strip
