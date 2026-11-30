// T4-27 MRD Shape — decode + CPU render (texture engine, kind 25).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_shape {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_shape_gen;
    return rec.v[kParam_SpinSpeed] != 0.0;
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_shape_gen;
    mrd::TextureArgs a;
    aegl::FillTextureOverlay(a, rec, kParam_Color, kParam_Blend, kParam_Opacity);
    a.kind = 25;
    a.k[0] = (float)(rec.v[kParam_Center] * a.inv_dsx);
    a.k[1] = (float)(rec.v2[kParam_Center] * a.inv_dsy);
    a.k[2] = (float)(rec.v[kParam_Radius] < 1.0 ? 1.0 : rec.v[kParam_Radius]);
    a.k[3] = (float)std::floor(rec.v[kParam_Points] + 0.5);  // whole lobes: no seam at 180 deg
    a.k[4] = (float)(rec.v[kParam_Pointiness] / 100.0);
    // Roundness 0..100% -> lobe exponent 4 .. 0.25 (50% = a plain cosine lobe).
    a.k[5] = (float)std::pow(4.0, 1.0 - 2.0 * rec.v[kParam_Roundness] / 100.0);
    a.k[6] = (float)(rec.v[kParam_Swirl] * 0.017453292519943295);
    // AE angles turn clockwise on screen (y down): negate for the engine's
    // atan2 + k7 lobe phase.
    a.k[7] = (float)(-(rec.v[kParam_Rotation] + rec.v[kParam_SpinSpeed] * rec.time_sec) * 0.017453292519943295);
    a.k[8] = (float)rec.v[kParam_Softness];
    a.k[9] = (float)rec.v[kParam_OutlineWidth];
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

}  // namespace fx_shape
