// T4-50 MRD Acid Stripes — decode + CPU render (texture engine, kind 23).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_psyko_stripes {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_psyko_stripes_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, -1, -1, -1, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, -1, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    return aegl::TextureCommonTimeVarying(rec, idx);
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_psyko_stripes_gen;
    mrd::TextureArgs a;
    const aegl::TextureParamIdx idx = {kParam_Size, -1, -1, -1, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, -1, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 23;
    const double ang = rec.v[kParam_StripeAngle] * 0.017453292519943295;
    a.k[0] = (float)std::cos(ang);
    a.k[1] = (float)std::sin(ang);
    a.k[2] = (float)(rec.v[kParam_SourceMix] / 100.0);
    a.k[3] = (float)(rec.v[kParam_StripeMix] / 100.0);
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

}  // namespace fx_psyko_stripes
