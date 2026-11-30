// T4-46 MRD Perspective Clouds — decode + CPU render (texture engine, kind 6).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "mrd/warps.h"
#include "effect_gen.h"

namespace fx_clouds_perspective {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_clouds_perspective_gen;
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
    using namespace fx_clouds_perspective_gen;
    const aegl::TextureParamIdx idx = {kParam_Size, kParam_Detail, kParam_Evolution,
                                       kParam_EvolutionSpeed, kParam_ShiftSpeedX,
                                       kParam_ShiftSpeedY, kParam_Seed, kParam_ColorMode,
                                       kParam_Color1, kParam_Color2, kParam_PaletteCycles,
                                       kParam_PalettePhase, kParam_PaletteSpeed, kParam_Blend,
                                       kParam_Opacity, kParam_FillLayer};
    mrd::TextureArgs a;
    aegl::FillTextureCommon(a, rec, idx);
    a.kind = 6;
    float fw = (float)rec.ref_width * rec.dsx, fh = (float)rec.ref_height * rec.dsy;
    if (fw < 1.f || fh < 1.f) {
        fw = (float)(rec.in_rect.right - rec.in_rect.left);
        fh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    const double D = rec.v[kParam_ZDistance] / 100.0 * std::sqrt((double)fw * fw + (double)fh * fh);
    double inv[9];
    const bool ok = mrd::PerspectivePlaneInverse(
        fw, fh, fw * 0.5, fh * 0.5, rec.v[kParam_Tilt] * 0.017453292519943295,
        rec.v[kParam_Swing] * 0.017453292519943295, rec.v[kParam_Roll] * 0.017453292519943295, D,
        1.0, inv);
    // Plane coords come out in render px; scale rows 0..1 to full-res px.
    if (ok) {
        for (int c = 0; c < 3; ++c) {
            a.k[c] = (float)(inv[c] * a.inv_dsx);
            a.k[3 + c] = (float)(inv[3 + c] * a.inv_dsy);
            a.k[6 + c] = (float)inv[6 + c];
        }
        // w at the frame center; detail fades as clamp(w * k9) drops below 1
        // toward the horizon. Horizon Fade 100% fades over the far two thirds
        // of the w range (larger = wider fade); 0 turns the fade off.
        const double wc = inv[6] * fw * 0.5 + inv[7] * fh * 0.5 + inv[8];
        const double hf = rec.v[kParam_HorizonFade] / 100.0;
        a.k[9] = (float)(wc > 1e-9 ? (hf > 1e-6 ? 3.0 / (hf * wc) : 1e20) : 0.0);
    } else {
        for (int c = 0; c < 9; ++c) a.k[c] = 0.f;
    }
    a.k[10] = (float)(rec.v[kParam_Contrast] / 100.0);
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

}  // namespace fx_clouds_perspective
