// T3-24 MRD Pixel Sort — decode + pad + CPU render (gather engine, op 37).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_pixel_sort {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const int m = a.i[3] < 2 ? 2 : (a.i[3] > 64 ? 64 : a.i[3]);
    *pad_x = a.i[0] == 1 ? 0 : m;
    *pad_y = a.i[0] == 1 ? m : 0;
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_pixel_sort_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 37;
    a.i[0] = (int)rec.v[kParam_Direction] == 2 ? 1 : 0;
    a.i[1] = std::min(std::max((int)rec.v[kParam_SortBy] - 1, 0), 3);
    a.i[2] = (int)rec.v[kParam_Order] == 2 ? 1 : 0;
    const float ds = aegl::GatherScale(rec);
    a.i[3] = std::min(std::max((int)std::lround(rec.v[kParam_Span] * ds), 2), 64);
    a.p[0] = (float)(rec.v[kParam_ThresholdLow] / 100.0);
    a.p[1] = (float)(rec.v[kParam_ThresholdHigh] / 100.0);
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_pixel_sort
