// T2-19 MRD Prism Lens — decode + pad + CPU render (gather engine, op 33).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_prism_lens {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const int d = (int)std::ceil(std::fabs(a.p[4]) * (1.f + a.p[5])) + 2;
    *pad_x = d;
    *pad_y = d;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_prism_lens_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_prism_lens_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 33;
    const float ds = aegl::GatherScale(rec);
    a.p[0] = (float)rec.v[kParam_Center];
    a.p[1] = (float)rec.v2[kParam_Center];
    a.p[2] = std::max((float)rec.v[kParam_ClearRadius], 0.f) * ds;
    a.i[0] = (int)(rec.v[kParam_Facets] + 0.5);
    a.p[3] = (float)(rec.v[kParam_Rotation] * 0.017453292519943295);
    a.p[4] = (float)rec.v[kParam_Shift] * ds;
    a.p[5] = std::min(std::max((float)(rec.v[kParam_Dispersion] / 100.0), 0.f), 1.f);
    a.p[6] = (float)(std::fabs(rec.v[kParam_EdgeSoftness]) * 0.017453292519943295);
    a.p[7] = (float)(rec.v[kParam_Mix] / 100.0);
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
        Clip,  // Repeat Edge Pixels keeps the result on the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_prism_lens
