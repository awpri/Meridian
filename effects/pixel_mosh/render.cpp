// T3-23 MRD Datamosh — decode + pad + CPU render (gather engine, op 41).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_pixel_mosh {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const float v = std::sqrt(a.p[4] * a.p[4] + a.p[5] * a.p[5]) + a.p[6];
    const int d = (int)std::ceil(v * (1.f + a.p[9])) + 2;
    *pad_x = d;
    *pad_y = d;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_pixel_mosh_gen;
    return rec.v[kParam_GlitchRate] != 0.0 || rec.v[kParam_Evolve] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_pixel_mosh_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 41;
    const float ds = aegl::GatherScale(rec);
    const double rate = std::max(rec.v[kParam_GlitchRate], 0.0);
    const int32_t key = (int32_t)std::floor(rec.time_sec * rate);
    a.p[0] = std::max((float)rec.v[kParam_BlockSize], 2.f);
    a.p[1] = (float)(rec.v[kParam_Corruption] / 100.0);
    const double th = rec.v[kParam_FlowDirection] * 0.017453292519943295;
    a.p[4] = (float)(std::sin(th) * rec.v[kParam_Flow]) * ds * 1.f;
    a.p[5] = (float)(std::cos(th) * rec.v[kParam_Flow]) * ds * 1.f;
    a.p[6] = std::max((float)rec.v[kParam_Turbulence], 0.f) * ds * 1.f;
    a.p[7] = std::max((float)rec.v[kParam_TurbulenceScale], 4.f);
    a.p[8] = (float)(rec.v[kParam_Smear] / 100.0);
    a.p[9] = std::min((float)(rec.v[kParam_ChromaSplit] / 100.0), 1.f);
    a.p[10] = (float)(rec.time_sec * rec.v[kParam_Evolve]);
    a.p[11] = (float)(rec.v[kParam_Mix] / 100.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973) + (uint32_t)key * 7919u;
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

}  // namespace fx_pixel_mosh
