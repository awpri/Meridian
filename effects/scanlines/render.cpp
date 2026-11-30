// T6-14 MRD Scanlines — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_scanlines {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_scanlines_gen;
    return rec.v[kParam_Noise] > 0.0 && rec.v[kParam_AnimateNoise] != 0.0;
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_scanlines_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpScanlines;
    a.i[0] = 0;
    a.p[0] = (float)(rec.v[kParam_LineSpacing] < 1.0 ? 1.0 : rec.v[kParam_LineSpacing]);
    a.p[1] = (float)(rec.v[kParam_Darkness] / 100.0);
    a.p[2] = (float)(rec.v[kParam_Noise] / 100.0 * 0.5);
    a.salt = 0xC0A5u + (rec.v[kParam_AnimateNoise] != 0.0 ? (uint32_t)rec.frame * 7919u : 0u);
    a.p[3] = (float)(rec.v[kParam_Phosphor] / 100.0);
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

}  // namespace fx_scanlines
