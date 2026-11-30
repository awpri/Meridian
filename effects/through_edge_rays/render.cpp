// T8-35 MRD Through Contour Rays — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/gather_effect.h"
#include "aegl/warp_effect.h"

namespace fx_through_edge_rays {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_edge_rays_gen;
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GatherArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunGatherCpu(sub, a);
                               });
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_edge_rays_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_edge_rays_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 8;
    a.p[0] = (float)rec.v[kParam_Center];
    a.p[1] = (float)rec.v2[kParam_Center];
    a.p[2] = std::min(std::max((float)(rec.v[kParam_RayLength] / 100.0), 0.f), 1.f);
    a.p[5] = (float)(rec.v[kParam_PeakIntensity] / 100.0) * e;
    a.p[6] = (float)(rec.v[kParam_Falloff] / 100.0) * 4.f / std::max(a.p[2], 0.01f);
    a.p[7] = rec.col[kParam_Tint][0];
    a.p[8] = rec.col[kParam_Tint][1];
    a.p[9] = rec.col[kParam_Tint][2];
    a.i[0] = std::max(1, (int)(rec.v[kParam_Samples] + 0.5));
    a.i[1] = 2;
    a.p[3] = (float)(rec.v[kParam_EdgeThreshold] / 100.0);
    a.p[10] = (float)(rec.v[kParam_EdgeGain] / 100.0);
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
        nullptr,  // clipping would drop the B side
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_through_edge_rays
