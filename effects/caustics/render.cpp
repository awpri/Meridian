// T2-24 MRD Caustics — decode + pad + CPU render (gather engine, op 23).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_caustics {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_caustics_gen;
    return rec.v[kParam_Speed] != 0.0 || rec.v[kParam_DriftSpeed] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_caustics_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 23;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    a.i[1] = (int)rec.v[kParam_Blend] == 1 ? 2 : 1;
    a.p[0] = std::max((float)rec.v[kParam_WaveSize], 2.f);
    a.i[0] = (int)(rec.v[kParam_Waves] + 0.5);
    a.p[1] = (float)(rec.v[kParam_Evolution] + rec.time_sec * rec.v[kParam_Speed]);
    a.p[2] = std::max((float)rec.v[kParam_Focus], 0.f);
    a.p[3] = std::max((float)rec.v[kParam_Sharpness], 0.1f);
    a.p[4] = std::max((float)rec.v[kParam_MaxBrightness], 1.f);
    a.p[5] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.p[6] = rec.col[kParam_Tint][0];
    a.p[7] = rec.col[kParam_Tint][1];
    a.p[8] = rec.col[kParam_Tint][2];
    a.p[9] = (float)(rec.v[kParam_Ambient] / 100.0);
    {
        const double da = rec.v[kParam_DriftAngle] * 0.017453292519943295;
        const double dd = rec.v[kParam_DriftSpeed] * rec.time_sec;
        a.p[10] = (float)(std::cos(da) * dd);
        a.p[11] = (float)(std::sin(da) * dd);
    }
    a.p[12] = std::min(std::max((float)(rec.v[kParam_SizeVariation] / 100.0), 0.f), 1.9f);
    a.p[13] = (float)(rec.v[kParam_Direction] * 0.017453292519943295);
    a.p[14] = std::min(std::max((float)(rec.v[kParam_DirectionSpread] / 100.0), 0.f), 1.f);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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

}  // namespace fx_caustics
