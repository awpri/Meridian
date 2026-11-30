// T4-37 MRD Noise Paint — decode + CPU render (texture engine, kind 21).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_texture_noise_paint {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_texture_noise_paint_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, kParam_Detail, kParam_Evolution, kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    return aegl::TextureCommonTimeVarying(rec, idx);
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_texture_noise_paint_gen;
    mrd::TextureArgs a;
    const aegl::TextureParamIdx idx = {kParam_Size, kParam_Detail, kParam_Evolution, kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 21;
    a.k[2] = (float)(rec.v[kParam_StrokeLength] / 8.0);
    a.k[3] = (float)(rec.v[kParam_BristleSize] < 0.5 ? 0.5 : rec.v[kParam_BristleSize]);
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

}  // namespace fx_texture_noise_paint
