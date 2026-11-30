// T8-69 MRD Energy Zap — decode + pad + CPU render (gather engine, op 34).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_energy_zap {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_energy_zap_gen;
    return rec.v[kParam_WiggleSpeed] != 0.0 || rec.v[kParam_LoopSpeed] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_energy_zap_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 34;
    const float ds = aegl::GatherScale(rec);
    a.i[2] = (int)(rec.v[kParam_Detail] + 0.5);
    a.i[3] = (int)(rec.v[kParam_Branches] + 0.5);
    a.p[18] = std::max((float)rec.v[kParam_Amplitude], 0.f) * ds;
    a.p[19] = std::max((float)rec.v[kParam_DetailSize] * ds, 1.f);
    a.p[20] = (float)(rec.time_sec * rec.v[kParam_WiggleSpeed]);
    a.p[21] = std::max((float)rec.v[kParam_CoreWidth], 0.1f) * ds;
    a.p[22] = std::max((float)rec.v[kParam_GlowWidth], 0.1f) * ds;
    a.p[23] = (float)(rec.v[kParam_CoreIntensity] / 100.0);
    a.p[24] = (float)(rec.v[kParam_GlowIntensity] / 100.0);
    for (int c = 0; c < 3; ++c) a.p[25 + c] = rec.col[kParam_GlowColor][c];
    a.p[28] = std::max((float)rec.v[kParam_VaryEndpoint], 0.f) * ds;
    a.p[31] = std::min(std::max((float)(rec.v[kParam_Jaggedness] / 100.0), 0.1f), 0.9f);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.i[1] = (int)(rec.v[kParam_Bolts] + 0.5);
    const double P[4][2] = {{rec.v[kParam_Point1], rec.v2[kParam_Point1]}, {rec.v[kParam_Point2], rec.v2[kParam_Point2]},
                            {rec.v[kParam_Point3], rec.v2[kParam_Point3]}, {rec.v[kParam_Point4], rec.v2[kParam_Point4]}};
    if ((int)rec.v[kParam_Path] == 1) {
        a.i[0] = 2;
        a.p[0] = (float)P[0][0];
        a.p[1] = (float)P[0][1];
        a.p[2] = (float)P[3][0];
        a.p[3] = (float)P[3][1];
    } else {
        // Catmull-Rom through the 4 points (phantom ends mirrored), 9 samples.
        a.i[0] = 9;
        for (int k = 0; k < 9; ++k) {
            const double s = 3.0 * k / 8.0;
            const int seg = std::min((int)s, 2);
            const double t = s - seg, t2 = t * t, t3 = t2 * t;
            for (int c = 0; c < 2; ++c) {
                const double p1 = P[seg][c], p2 = P[seg + 1][c];
                const double p0 = seg > 0 ? P[seg - 1][c] : 2.0 * p1 - p2;
                const double p3 = seg < 2 ? P[seg + 2][c] : 2.0 * p2 - p1;
                a.p[2 * k + c] = (float)(0.5 * (2.0 * p1 + (p2 - p0) * t + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2 +
                                                (3.0 * p1 - p0 - 3.0 * p2 + p3) * t3));
            }
        }
    }
    const double ls = rec.v[kParam_LoopSpeed];
    if (ls != 0.0) {
        const double len = std::min(std::max(rec.v[kParam_BoltLength] / 100.0, 0.01), 1.0);
        double ph = rec.time_sec * ls;
        ph = ph - std::floor(ph);
        a.p[30] = (float)(ph * (1.0 + len));
        a.p[29] = a.p[30] - (float)len;
    } else {
        a.p[29] = 0.f;
        a.p[30] = 1.f;
    }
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

}  // namespace fx_energy_zap
