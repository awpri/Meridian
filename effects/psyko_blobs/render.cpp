// T4-49 MRD Acid Blobs — decode + CPU render (texture engine, kind 22).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"

namespace fx_psyko_blobs {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_psyko_blobs_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, -1, -1, -1, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    return aegl::TextureCommonTimeVarying(rec, idx);
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_psyko_blobs_gen;
    mrd::TextureArgs a;
    const aegl::TextureParamIdx idx = {kParam_Size, -1, -1, -1, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode, kParam_Color1,
                                       kParam_Color2, kParam_PaletteCycles, kParam_PalettePhase,
                                       kParam_PaletteSpeed, kParam_Blend, kParam_Opacity,
                                       kParam_FillLayer};
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 22;
    a.k[2] = (float)(rec.v[kParam_SourceMix] / 100.0);
    a.k[3] = (float)(rec.v[kParam_BlobSize] / 100.0);
    a.k[4] = (float)(rec.v[kParam_BlobSoftness] / 100.0);
    a.k[5] = (float)(rec.v[kParam_BlobMix] / 100.0);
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

}  // namespace fx_psyko_blobs
