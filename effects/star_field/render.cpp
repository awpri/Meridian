// T2-28 MRD Star Field — decode + pad + CPU render (gather engine, op 20).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_star_field {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_star_field_gen;
    return rec.v[kParam_Twinkle] != 0.0 || rec.v[kParam_DriftSpeed] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_star_field_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 20;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.i[0] = (int)rec.v[kParam_Mode] == 2 ? 2 : 1;
    a.p[0] = std::max((float)rec.v[kParam_StarSpacing], 4.f);
    a.p[1] = a.p[0] * 0.43f;
    a.p[2] = (float)(rec.v[kParam_Density] / 100.0);
    // Sigma capped so a star's reach (1.5 sigma max x ~5) stays in the 3x3 cells.
    a.p[3] = std::min(std::max((float)rec.v[kParam_StarSize], 0.05f), a.p[1] / 7.5f);
    a.p[4] = std::max((float)rec.v[kParam_BrightnessFalloff], 0.1f);
    a.p[5] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.p[6] = (float)(rec.v[kParam_ColorVariation] / 100.0);
    a.p[7] = std::min(std::max((float)(rec.v[kParam_Twinkle] / 100.0), 0.f), 1.f);
    a.p[8] = (float)(rec.time_sec * rec.v[kParam_TwinkleSpeed]);
    a.p[9] = (float)(rec.v[kParam_Nebula] / 100.0);
    a.p[10] = std::max((float)rec.v[kParam_NebulaSize], 4.f);
    a.p[11] = rec.col[kParam_NebulaColor][0];
    a.p[12] = rec.col[kParam_NebulaColor][1];
    a.p[13] = rec.col[kParam_NebulaColor][2];
    a.i[1] = (int)(seed ^ 0x7F4A7C15u);
    {
        const double da = rec.v[kParam_DriftAngle] * 0.017453292519943295;
        const double dd = rec.v[kParam_DriftSpeed] * rec.time_sec;
        a.p[14] = (float)(std::cos(da) * dd);
        a.p[15] = (float)(std::sin(da) * dd);
    }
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_star_field
