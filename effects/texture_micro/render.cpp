// T4-33 MRD Micro Texture — decode + CPU render (texture engine, kind 11).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_texture_micro {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_texture_micro_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, kParam_Detail, kParam_Evolution,
                                       kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode,
                                       kParam_Color1, kParam_Color2, kParam_PaletteCycles,
                                       kParam_PalettePhase, kParam_PaletteSpeed, kParam_Blend,
                                       kParam_Opacity, kParam_FillLayer};
    return aegl::TextureCommonTimeVarying(rec, idx);
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_texture_micro_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, kParam_Detail, kParam_Evolution,
                                       kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode,
                                       kParam_Color1, kParam_Color2, kParam_PaletteCycles,
                                       kParam_PalettePhase, kParam_PaletteSpeed, kParam_Blend,
                                       kParam_Opacity, kParam_FillLayer};
    mrd::TextureArgs a;
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 11;
    const double la = rec.v[kParam_LightAngle] * 0.017453292519943295;
    a.k[0] = (float)std::sin(la);
    a.k[1] = (float)-std::cos(la);
    a.k[2] = (float)(rec.v[kParam_Bump] / 100.0);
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

}  // namespace fx_texture_micro
