// T4-26 MRD Grid — decode + CPU render (texture engine, kind 24).
#include "render.h"

#include <cmath>

#include "aegl/texture_effect.h"
#include "effect_gen.h"
#include "mrd/warps.h"

namespace fx_grid {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTextureCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_grid_gen;
    return rec.v[kParam_ShiftSpeedX] != 0.0 || rec.v[kParam_ShiftSpeedY] != 0.0;
}

}  // namespace

mrd::TextureArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_grid_gen;
    mrd::TextureArgs a;
    aegl::FillTextureOverlay(a, rec, kParam_Color, kParam_Blend, kParam_Opacity);
    a.kind = 24;
    a.cell = (float)(rec.v[kParam_Spacing] < 2.0 ? 2.0 : rec.v[kParam_Spacing]);
    a.shx = (float)(rec.v[kParam_ShiftX] + rec.v[kParam_ShiftSpeedX] * rec.time_sec);
    a.shy = (float)(rec.v[kParam_ShiftY] + rec.v[kParam_ShiftSpeedY] * rec.time_sec);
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
    // Plane coords come out in render px; scale rows 0..1 to full-res px
    // (centered on the frame center so Spacing grows from the middle).
    if (ok) {
        for (int c = 0; c < 3; ++c) {
            a.k[c] = (float)(inv[c] * a.inv_dsx);
            a.k[3 + c] = (float)(inv[3 + c] * a.inv_dsy);
            a.k[6 + c] = (float)inv[6 + c];
        }
        // w at the frame center; coverage fades as clamp(w * k9) drops below 1
        // toward the horizon. Horizon Fade 100% fades over the far two thirds
        // of the w range; 0 turns the fade off.
        const double wc = inv[6] * fw * 0.5 + inv[7] * fh * 0.5 + inv[8];
        const double hf = rec.v[kParam_HorizonFade] / 100.0;
        a.k[9] = (float)(wc > 1e-9 ? (hf > 1e-6 ? 3.0 / (hf * wc) : 1e20) : 0.0);
    } else {
        for (int c = 0; c < 9; ++c) a.k[c] = 0.f;
    }
    a.k[10] = (float)(rec.v[kParam_LineWidth] / a.cell);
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

}  // namespace fx_grid
