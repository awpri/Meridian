// T4-36 MRD Noise Emboss — decode + CPU render (texture engine, kind 12).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_texture_noise_emboss {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_texture_noise_emboss_gen;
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
    using namespace fx_texture_noise_emboss_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, kParam_Detail, kParam_Evolution,
                                       kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode,
                                       kParam_Color1, kParam_Color2, kParam_PaletteCycles,
                                       kParam_PalettePhase, kParam_PaletteSpeed, kParam_Blend,
                                       kParam_Opacity, kParam_FillLayer};
    mrd::TextureArgs a;
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 12;
    const double la = rec.v[kParam_LightAngle] * 0.017453292519943295;
    const double el = rec.v[kParam_Elevation] * 0.017453292519943295;
    a.k[0] = (float)(std::sin(la) * std::cos(el));
    a.k[1] = (float)(-std::cos(la) * std::cos(el));
    a.k[2] = (float)std::sin(el);
    a.k[3] = (float)(rec.v[kParam_Bump] / 100.0);
    a.k[4] = (float)rec.v[kParam_Shininess];
    a.k[5] = (float)(rec.v[kParam_Specular] / 100.0);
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

}  // namespace fx_texture_noise_emboss
