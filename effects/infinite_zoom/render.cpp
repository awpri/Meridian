// T3-22 MRD Infinite Zoom — decode + pad + CPU render (gather engine, op 24).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "aegl/warp_effect.h"

namespace fx_infinite_zoom {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_infinite_zoom_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_infinite_zoom_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 24;
    a.p[0] = (float)rec.v[kParam_Center];
    a.p[1] = (float)rec.v2[kParam_Center];
    a.p[2] = (float)std::log(std::min(std::max(rec.v[kParam_CopyScale] / 100.0, 0.05), 0.95));
    const double z = rec.v[kParam_Zoom];
    a.p[3] = (float)(z - std::floor(z));  // copies are identical: only the phase matters
    a.p[4] = (float)(rec.v[kParam_Spin] * 0.017453292519943295);
    a.i[0] = std::min(std::max((int)(rec.v[kParam_Copies] + 0.5), 1), 12);
    a.i[1] = rec.v[kParam_SmallerInFront] != 0.0 ? 0 : 1;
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

}  // namespace fx_infinite_zoom
