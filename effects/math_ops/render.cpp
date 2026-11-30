// T5-08 MRD Math Ops — decode + CPU render (two-layer blend engine).
#include "render.h"

#include <algorithm>

#include "aegl/blend_effect.h"
#include "effect_gen.h"

namespace fx_math_ops {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunBlendCpu(ctx, Decode(rec));
}

}  // namespace

mrd::BlendArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_math_ops_gen;
    mrd::BlendArgs a;
    a.kind = 2;
    a.mode = std::min(std::max((int)rec.v[kParam_Operation], 1), mrd::kBlendModeCount);
    a.opacity = (float)(rec.v[kParam_Amount] / 100.0);
    a.use_const = (int)rec.v[kParam_Operand] == 1 ? 1 : 0;
    for (int c = 0; c < 3; ++c) a.k[c] = rec.col[kParam_Value][c];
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
        nullptr,  // either input may be visible anywhere it has pixels
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_math_ops
