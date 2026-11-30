// T2-15 MRD Laser Beam — decode + pad + CPU render (gather engine, op 31).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_laser_beam {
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
    using namespace fx_laser_beam_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 31;
    a.p[0] = (float)rec.v[kParam_Source];
    a.p[1] = (float)rec.v2[kParam_Source];
    a.p[2] = (float)rec.v[kParam_Target];
    a.p[3] = (float)rec.v2[kParam_Target];
    const float ds = aegl::GatherScale(rec);
    double ts = rec.time_sec - rec.v[kParam_FireTime];
    const double rep = rec.v[kParam_RepeatEvery];
    if (ts >= 0.0 && rep > 0.0) ts = ts - rep * std::floor(ts / rep);
    a.p[5] = (float)(rec.v[kParam_BoltLength] / 100.0);
    if (ts < 0.0) {
        a.p[4] = 0.f;  // not fired yet
    } else if (rec.v[kParam_TravelTime] <= 0.0) {
        a.p[4] = 1.f;  // continuous beam
        a.p[5] = 1.f;
    } else {
        a.p[4] = (float)(ts / rec.v[kParam_TravelTime]);
    }
    a.p[6] = std::max((float)rec.v[kParam_CoreWidth], 0.1f) * ds;
    a.p[7] = std::max((float)rec.v[kParam_GlowWidth], 0.1f) * ds;
    a.p[8] = (float)(rec.v[kParam_GlowIntensity] / 100.0);
    for (int c = 0; c < 3; ++c) a.p[9 + c] = rec.col[kParam_Color][c];
    a.p[12] = (float)(rec.v[kParam_Perspective] / 100.0);
    a.p[13] = (float)(rec.v[kParam_CoreIntensity] / 100.0);
    a.p[14] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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

}  // namespace fx_laser_beam
