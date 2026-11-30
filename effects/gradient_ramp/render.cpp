// T5-07 MRD Gradient Ramp — decode + pad + CPU render (gather engine, op 42).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_gradient_ramp {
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
    using namespace fx_gradient_ramp_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 42;
    a.i[0] = std::min(std::max((int)rec.v[kParam_Shape], 1), 5);
    a.p[0] = (float)rec.v[kParam_Start];
    a.p[1] = (float)rec.v2[kParam_Start];
    a.p[2] = (float)rec.v[kParam_End];
    a.p[3] = (float)rec.v2[kParam_End];
    const int n = std::min(std::max((int)std::lround(rec.v[kParam_Stops]), 2), 6);
    a.i[1] = n;
    a.i[2] = (int)rec.v[kParam_Interpolation] == 2 ? 2 : 1;
    a.i[3] = std::min(std::max((int)rec.v[kParam_Repeat] - 1, 0), 2);
    // Stops sorted by position (stable: equal positions keep their order).
    struct Stop { float c[3]; float t; };
    Stop s[6];
    const int kc[6] = {kParam_Color1, kParam_Color2, kParam_Color3, kParam_Color4, kParam_Color5, kParam_Color6};
    const int kp[6] = {kParam_Position1, kParam_Position2, kParam_Position3, kParam_Position4, kParam_Position5, kParam_Position6};
    for (int k = 0; k < n; ++k) {
        for (int c = 0; c < 3; ++c) s[k].c[c] = rec.col[kc[k]][c];
        s[k].t = (float)(std::min(std::max(rec.v[kp[k]], 0.0), 100.0) / 100.0);
    }
    std::stable_sort(s, s + n, [](const Stop& l, const Stop& r) { return l.t < r.t; });
    for (int k = 0; k < 6; ++k) {
        const Stop& q = s[k < n ? k : n - 1];
        a.p[4 + 4 * k] = q.c[0];
        a.p[5 + 4 * k] = q.c[1];
        a.p[6 + 4 * k] = q.c[2];
        a.p[7 + 4 * k] = q.t;
    }
    a.p[28] = (float)(rec.v[kParam_Opacity] / 100.0);
    a.p[29] = (float)(rec.v[kParam_Dither] / 100.0) * (2.f / 255.f);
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

}  // namespace fx_gradient_ramp
