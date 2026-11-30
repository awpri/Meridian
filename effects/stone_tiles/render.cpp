// T4-25 MRD Stone Tiles — decode + pad + CPU render (gather engine, op 39).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_stone_tiles {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    const int d = (int)std::ceil(1.6f * a.p[0] / a.inv_dsx) + 2;
    *pad_x = d;
    *pad_y = d;
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_stone_tiles_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 39;
    const float ds = aegl::GatherScale(rec);
    a.p[0] = std::max((float)rec.v[kParam_TileSize], 3.f);
    a.p[1] = (float)(rec.v[kParam_VaryShape] / 100.0);
    a.p[2] = std::max((float)rec.v[kParam_GroutWidth], 0.f);
    for (int c = 0; c < 3; ++c) a.p[3 + c] = rec.col[kParam_GroutColor][c];
    a.p[6] = (float)(rec.v[kParam_Bevel] / 100.0);
    a.p[7] = std::max((float)rec.v[kParam_BevelWidth], 0.1f);
    a.p[8] = (float)(rec.v[kParam_LightAngle] * 0.017453292519943295);
    a.p[9] = (float)(rec.v[kParam_ColorVariation] / 100.0);
    a.p[10] = (float)(rec.v[kParam_Texture] / 100.0);
    a.p[11] = std::max((float)(rec.v[kParam_TextureScale] / 100.0), 0.01f);
    a.p[12] = 0.7f / std::max(ds, 1e-3f);
    a.p[13] = (float)(rec.v[kParam_Mix] / 100.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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
        nullptr,  // light spreads past the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_stone_tiles
