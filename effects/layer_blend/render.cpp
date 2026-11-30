// T9-09 MRD Layer — decode + CPU render (two-layer blend engine).
#include "render.h"

#include <algorithm>

#include "aegl/blend_effect.h"
#include "effect_gen.h"

namespace fx_layer_blend {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunBlendCpu(ctx, Decode(rec));
}

}  // namespace

mrd::BlendArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_layer_blend_gen;
    mrd::BlendArgs a;
    a.kind = 1;
    a.swap = 1;  // this layer on top
    a.mode = std::min(std::max((int)rec.v[kParam_BlendMode], 1), mrd::kBlendModeCount);
    a.opacity = (float)(rec.v[kParam_Opacity] / 100.0);
    a.adjust = 1;
    for (int c = 0; c < 3; ++c) {
        a.darks[0][c] = rec.col[kParam_FgDarks][c];
        a.lights[0][c] = rec.col[kParam_FgLights][c];
    }
    a.sat[0] = (float)(rec.v[kParam_FgSaturation] / 100.0);
    for (int c = 0; c < 3; ++c) {
        a.darks[1][c] = rec.col[kParam_BgDarks][c];
        a.lights[1][c] = rec.col[kParam_BgLights][c];
    }
    a.sat[1] = (float)(rec.v[kParam_BgSaturation] / 100.0);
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

}  // namespace fx_layer_blend
