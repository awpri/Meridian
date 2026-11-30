// T2-20 MRD Hotspots — decode + CPU render (color-op engine op 23; the
// catalog's Hotspots: the areas brighter than a threshold, colors intact).
#include "render.h"

#include <algorithm>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_hotspots {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_hotspots_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpHotspots;
    a.i[0] = (int)rec.v[kParam_Mode] == 2 ? 2 : 1;
    a.p[0] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.p[1] = (float)(std::max(rec.v[kParam_Softness], 0.0) / 100.0);
    a.p[2] = (float)(std::max(rec.v[kParam_Boost], 0.0) / 100.0);
    a.p[3] = (float)(rec.v[kParam_Amount] / 100.0);
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // clip_output_to_input
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_hotspots
