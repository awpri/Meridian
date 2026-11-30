// T4-34 MRD Moire — decode + CPU render (texture engine, kind 16).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_texture_moire {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_texture_moire_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, -1, kParam_Evolution, kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, -1, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    return aegl::TextureCommonTimeVarying(rec, idx) || (rec.v[kParam_MoireSpeed] != 0.0);
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_texture_moire_gen;
    mrd::TextureArgs a;
    const aegl::TextureParamIdx idx = {kParam_Size, -1, kParam_Evolution, kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, -1, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 16;
    const double sa = rec.v[kParam_SeparationAngle] * 0.017453292519943295;
    const double hs = rec.v[kParam_Separation] * 0.5;
    const double cx = rec.v[kParam_Center] * a.inv_dsx, cy = rec.v2[kParam_Center] * a.inv_dsy;
    a.k[0] = (float)(cx - hs * std::cos(sa));
    a.k[1] = (float)(cy - hs * std::sin(sa));
    a.k[2] = (float)(cx + hs * std::cos(sa));
    a.k[3] = (float)(cy + hs * std::sin(sa));
    a.k[4] = (float)(rec.v[kParam_RingRatio] < 0.05 ? 0.05 : rec.v[kParam_RingRatio]);
    a.k[5] = (float)((rec.v[kParam_MoirePhase] + rec.v[kParam_MoireSpeed] * rec.time_sec) * 0.017453292519943295);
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

}  // namespace fx_texture_moire
