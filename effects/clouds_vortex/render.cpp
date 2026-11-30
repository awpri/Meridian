// T4-48 MRD Vortex Clouds — decode + CPU render (texture engine, kind 5).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_clouds_vortex {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_clouds_vortex_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, kParam_Detail, kParam_Evolution,
                                       kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode,
                                       kParam_Color1, kParam_Color2, kParam_PaletteCycles,
                                       kParam_PalettePhase, kParam_PaletteSpeed, kParam_Blend,
                                       kParam_Opacity, kParam_FillLayer};
    return aegl::TextureCommonTimeVarying(rec, idx) || (rec.v[kParam_TwistSpeed] != 0.0);
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_clouds_vortex_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, kParam_Detail, kParam_Evolution,
                                       kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode,
                                       kParam_Color1, kParam_Color2, kParam_PaletteCycles,
                                       kParam_PalettePhase, kParam_PaletteSpeed, kParam_Blend,
                                       kParam_Opacity, kParam_FillLayer};
    mrd::TextureArgs a;
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 5;
    a.k[0] = (float)(rec.v[kParam_Center] * a.inv_dsx);
    a.k[1] = (float)(rec.v2[kParam_Center] * a.inv_dsy);
    a.k[2] = (float)(1.0 / (rec.v[kParam_Radius] < 1.0 ? 1.0 : rec.v[kParam_Radius]));
    a.k[3] = (float)((rec.v[kParam_Twist] + rec.v[kParam_TwistSpeed] * rec.time_sec) * 0.017453292519943295);
    a.k[4] = (float)(rec.v[kParam_Contrast] / 100.0);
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

}  // namespace fx_clouds_vortex
