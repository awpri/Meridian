// T4-32 MRD Loops — decode + CPU render (texture engine, kind 18).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_texture_loops {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_texture_loops_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, -1, kParam_Evolution, kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    return aegl::TextureCommonTimeVarying(rec, idx);
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_texture_loops_gen;
    mrd::TextureArgs a;
    const aegl::TextureParamIdx idx = {kParam_Size, -1, kParam_Evolution, kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 18;
    a.k[2] = (float)(rec.v[kParam_RedSize] / 100.0);
    a.k[3] = (float)(rec.v[kParam_GreenSize] / 100.0);
    a.k[4] = (float)(rec.v[kParam_BlueSize] / 100.0);
    a.k[5] = (float)(rec.v[kParam_LoopRadius] / 100.0);
    a.k[6] = (float)(rec.v[kParam_Thickness] / 100.0);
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

}  // namespace fx_texture_loops
