// T2-13 MRD Light Rays — decode + pad + CPU render (gather engine, op 8).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "aegl/warp_effect.h"

namespace fx_light_rays {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_light_rays_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 8;
    a.p[0] = (float)rec.v[kParam_Center];
    a.p[1] = (float)rec.v2[kParam_Center];
    a.p[2] = std::min(std::max((float)(rec.v[kParam_RayLength] / 100.0), 0.f), 1.f);
    a.p[5] = (float)(rec.v[kParam_Intensity] / 100.0);
    // Falloff is relative to the ray's own length.
    a.p[6] = (float)(rec.v[kParam_Falloff] / 100.0) * 4.f / std::max(a.p[2], 0.01f);
    a.p[7] = rec.col[kParam_Tint][0];
    a.p[8] = rec.col[kParam_Tint][1];
    a.p[9] = rec.col[kParam_Tint][2];
    a.i[0] = std::max(1, (int)(rec.v[kParam_Samples] + 0.5));
    a.i[1] = 1;
    a.p[3] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.p[4] = (float)(rec.v[kParam_Knee] / 100.0);
    a.p[15] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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

}  // namespace fx_light_rays
