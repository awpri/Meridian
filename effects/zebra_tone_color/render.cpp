// T6-26 MRD Zebra Tone Color — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_zebra_tone_color {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_zebra_tone_color_gen;
    return rec.v[kParam_PhaseSpeed] != 0.0;
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_zebra_tone_color_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpZebraTone;
    a.i[0] = 2;
    a.p[0] = (float)rec.v[kParam_Cycles];
    a.p[1] = (float)((rec.v[kParam_Phase] + rec.v[kParam_PhaseSpeed] * rec.time_sec) * 0.017453292519943295);
    a.p[2] = (float)(rec.v[kParam_Amount] / 100.0);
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_zebra_tone_color
