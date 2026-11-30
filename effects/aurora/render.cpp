// T2-29 MRD Aurora — decode + pad + CPU render (gather engine, op 32).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_aurora {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_aurora_gen;
    return rec.v[kParam_RippleSpeed] != 0.0 || rec.v[kParam_FoldSpeed] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_aurora_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 32;
    const float ds = aegl::GatherScale(rec);
    a.p[0] = (float)rec.v[kParam_Point1];
    a.p[1] = (float)rec.v2[kParam_Point1];
    a.p[2] = (float)rec.v[kParam_Point2];
    a.p[3] = (float)rec.v2[kParam_Point2];
    a.p[4] = (float)rec.v[kParam_Point3];
    a.p[5] = (float)rec.v2[kParam_Point3];
    a.p[6] = (float)rec.v[kParam_Point4];
    a.p[7] = (float)rec.v2[kParam_Point4];
    a.p[8] = (float)rec.v[kParam_RippleAmplitude] * ds;
    a.p[9] = std::max((float)rec.v[kParam_RippleWavelength], 4.f) * ds;
    a.p[10] = (float)(6.283185307179586 * rec.v[kParam_RippleSpeed] * rec.time_sec);
    a.p[11] = std::max((float)rec.v[kParam_CurtainHeight], 1.f) * ds;
    a.p[12] = std::max((float)rec.v[kParam_FoldSize], 1.f) * ds;
    a.p[13] = (float)(rec.v[kParam_FoldSpeed] * rec.time_sec);
    for (int c = 0; c < 3; ++c) {
        a.p[14 + c] = rec.col[kParam_BottomColor][c];
        a.p[17 + c] = rec.col[kParam_TopColor][c];
    }
    a.p[20] = (float)(rec.v[kParam_Intensity] / 100.0);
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

}  // namespace fx_aurora
