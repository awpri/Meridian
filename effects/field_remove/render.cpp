// T6-23 MRD Field Remove — decode + pad + CPU render (gather engine, op 40).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_field_remove {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 2;
    *pad_y = 2;
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_field_remove_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 40;
    a.i[0] = (int)rec.v[kParam_KeepField] == 2 ? 1 : 0;
    a.i[1] = std::min(std::max((int)rec.v[kParam_Method] - 1, 0), 2);
    a.i[2] = rec.v[kParam_ShowMatte] != 0.0 ? 1 : 0;
    const float th = (float)(rec.v[kParam_Threshold] / 100.0);
    a.p[0] = th * th;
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

}  // namespace fx_field_remove
