// T2-18 MRD Flare Designer — decode + CPU render (free-lens engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/freelens_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_free_lens {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunFreeLensCpu(ctx, Decode(rec));
}

}  // namespace

mrd::FreeLensArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_free_lens_gen;
    mrd::FreeLensArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    // Size unit: Scale x a tenth of the frame diagonal (render px), as MRD Lens Flare.
    const float unit = std::max((float)(rec.v[kParam_Scale] / 100.0) * 0.1f * std::sqrt(lw * lw + lh * lh), 0.5f);
    a.lx = (float)rec.v[kParam_LightPosition];
    a.ly = (float)rec.v2[kParam_LightPosition];
    a.px = (float)rec.v[kParam_Pivot];
    a.py = (float)rec.v2[kParam_Pivot];
    a.bright = (float)(rec.v[kParam_Brightness] / 100.0);
    a.only = rec.v[kParam_GlowOnly] != 0.0 ? 1 : 0;
    {
        mrd::LensElement& e = a.e[0];
        e.kind = (int)rec.v[kParam_E1Type];
        e.sides = std::min(std::max((int)std::lround(rec.v[kParam_E1Sides]), 3), 12);
        e.pos = (float)(rec.v[kParam_E1Position] / 100.0);
        e.size = std::max((float)(rec.v[kParam_E1Size] / 100.0), 0.f) * unit;
        e.soft = (float)(rec.v[kParam_E1Softness] / 100.0);
        e.inten = (float)(rec.v[kParam_E1Intensity] / 100.0);
        for (int c = 0; c < 3; ++c) e.col[c] = rec.col[kParam_E1Color][c];
        e.rot = (float)(rec.v[kParam_E1Rotation] * 0.017453292519943295);
        e.disp = std::min(std::max((float)(rec.v[kParam_E1Dispersion] / 100.0), 0.f), 0.9f);
    }
    {
        mrd::LensElement& e = a.e[1];
        e.kind = (int)rec.v[kParam_E2Type];
        e.sides = std::min(std::max((int)std::lround(rec.v[kParam_E2Sides]), 3), 12);
        e.pos = (float)(rec.v[kParam_E2Position] / 100.0);
        e.size = std::max((float)(rec.v[kParam_E2Size] / 100.0), 0.f) * unit;
        e.soft = (float)(rec.v[kParam_E2Softness] / 100.0);
        e.inten = (float)(rec.v[kParam_E2Intensity] / 100.0);
        for (int c = 0; c < 3; ++c) e.col[c] = rec.col[kParam_E2Color][c];
        e.rot = (float)(rec.v[kParam_E2Rotation] * 0.017453292519943295);
        e.disp = std::min(std::max((float)(rec.v[kParam_E2Dispersion] / 100.0), 0.f), 0.9f);
    }
    {
        mrd::LensElement& e = a.e[2];
        e.kind = (int)rec.v[kParam_E3Type];
        e.sides = std::min(std::max((int)std::lround(rec.v[kParam_E3Sides]), 3), 12);
        e.pos = (float)(rec.v[kParam_E3Position] / 100.0);
        e.size = std::max((float)(rec.v[kParam_E3Size] / 100.0), 0.f) * unit;
        e.soft = (float)(rec.v[kParam_E3Softness] / 100.0);
        e.inten = (float)(rec.v[kParam_E3Intensity] / 100.0);
        for (int c = 0; c < 3; ++c) e.col[c] = rec.col[kParam_E3Color][c];
        e.rot = (float)(rec.v[kParam_E3Rotation] * 0.017453292519943295);
        e.disp = std::min(std::max((float)(rec.v[kParam_E3Dispersion] / 100.0), 0.f), 0.9f);
    }
    {
        mrd::LensElement& e = a.e[3];
        e.kind = (int)rec.v[kParam_E4Type];
        e.sides = std::min(std::max((int)std::lround(rec.v[kParam_E4Sides]), 3), 12);
        e.pos = (float)(rec.v[kParam_E4Position] / 100.0);
        e.size = std::max((float)(rec.v[kParam_E4Size] / 100.0), 0.f) * unit;
        e.soft = (float)(rec.v[kParam_E4Softness] / 100.0);
        e.inten = (float)(rec.v[kParam_E4Intensity] / 100.0);
        for (int c = 0; c < 3; ++c) e.col[c] = rec.col[kParam_E4Color][c];
        e.rot = (float)(rec.v[kParam_E4Rotation] * 0.017453292519943295);
        e.disp = std::min(std::max((float)(rec.v[kParam_E4Dispersion] / 100.0), 0.f), 0.9f);
    }
    {
        mrd::LensElement& e = a.e[4];
        e.kind = (int)rec.v[kParam_E5Type];
        e.sides = std::min(std::max((int)std::lround(rec.v[kParam_E5Sides]), 3), 12);
        e.pos = (float)(rec.v[kParam_E5Position] / 100.0);
        e.size = std::max((float)(rec.v[kParam_E5Size] / 100.0), 0.f) * unit;
        e.soft = (float)(rec.v[kParam_E5Softness] / 100.0);
        e.inten = (float)(rec.v[kParam_E5Intensity] / 100.0);
        for (int c = 0; c < 3; ++c) e.col[c] = rec.col[kParam_E5Color][c];
        e.rot = (float)(rec.v[kParam_E5Rotation] * 0.017453292519943295);
        e.disp = std::min(std::max((float)(rec.v[kParam_E5Dispersion] / 100.0), 0.f), 0.9f);
    }
    {
        mrd::LensElement& e = a.e[5];
        e.kind = (int)rec.v[kParam_E6Type];
        e.sides = std::min(std::max((int)std::lround(rec.v[kParam_E6Sides]), 3), 12);
        e.pos = (float)(rec.v[kParam_E6Position] / 100.0);
        e.size = std::max((float)(rec.v[kParam_E6Size] / 100.0), 0.f) * unit;
        e.soft = (float)(rec.v[kParam_E6Softness] / 100.0);
        e.inten = (float)(rec.v[kParam_E6Intensity] / 100.0);
        for (int c = 0; c < 3; ++c) e.col[c] = rec.col[kParam_E6Color][c];
        e.rot = (float)(rec.v[kParam_E6Rotation] * 0.017453292519943295);
        e.disp = std::min(std::max((float)(rec.v[kParam_E6Dispersion] / 100.0), 0.f), 0.9f);
    }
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
        nullptr,  // light spreads over the layer only (no pad)
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_free_lens
