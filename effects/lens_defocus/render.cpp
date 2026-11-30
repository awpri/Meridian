// T1-12 MRD Lens Defocus — decode + pad + CPU render (gather engine, op 7).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_lens_defocus {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = a.i[0] + 1;
    *pad_y = a.i[0] + 1;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_lens_defocus_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_lens_defocus_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 7;
    const float r = (float)rec.v[kParam_Radius];
    const float ca = (float)(rec.v[kParam_ChromaticAberration] / 100.0);
    const float rad[4] = {r * (1.f - ca), r, r * (1.f + ca), r};
    // Radii in render px (full-res x mean downsample), capped to the reach.
    const float sc = aegl::GatherScale(rec);
    const float cap = (float)(mrd::kGatherMaxDefocusRadius - 1);
    float rmax = 0.f;
    for (int c = 0; c < 4; ++c) {
        a.p[c] = std::min(std::max(rad[c] * sc, 0.f), cap);
        rmax = std::max(rmax, a.p[c]);
    }
    a.i[0] = std::min((int)std::ceil(rmax) + 1, mrd::kGatherMaxDefocusRadius);
    const int pts = (int)std::floor(rec.v[kParam_IrisPoints] + 0.5);
    a.i[1] = pts < 3 ? 0 : std::min(pts, 12);
    a.p[6] = rec.v[kParam_UseGamma] != 0.0 ? (float)std::max(rec.v[kParam_Gamma], 0.1) : 1.f;
    // Frame center / half-diagonal (render px) for the cat's-eye clip.
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    a.p[12] = lw * 0.5f;
    a.p[13] = lh * 0.5f;
    a.p[14] = 2.f / std::max(std::sqrt(lw * lw + lh * lh), 1.f);
    a.p[4] = (float)(rec.v[kParam_IrisRotation] * 0.017453292519943295);
    a.p[5] = (float)(rec.v[kParam_Roundness] / 100.0);
    // Highlight boost acts in the gamma domain: threshold t -> t^gamma.
    a.p[7] = (float)std::pow(rec.v[kParam_HighlightThreshold] / 100.0, (double)a.p[6]);
    a.p[8] = (float)(rec.v[kParam_HighlightBoost] / 100.0);
    a.p[10] = (float)(rec.v[kParam_RimBrightness] / 100.0);
    a.p[11] = (float)(rec.v[kParam_CatsEye] / 100.0);
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        Clip,  // Repeat Edge Pixels keeps the result on the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_lens_defocus
