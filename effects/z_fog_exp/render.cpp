// T6-28 MRD Z Fog Exponential — decode + pad + CPU render (relief engine, mode 14).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/depth_source.h"
#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_z_fog_exp {
namespace {

// Frames besides the current one: only the estimate looks at other times.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    return aegl::DepthSourceFrames(Source(rec), aegl::kDepthEstimateRadius, off, max);
}

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    aegl::ReliefPad(Decode(rec), pad_x, pad_y);
    aegl::DepthSourcePad(rec, Source(rec), pad_x, pad_y);  // the estimate needs every frame whole (mrd/depth.h)
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::ReliefArgs a = Decode(rec);
    const int source = Source(rec);
    if (aegl::DepthSourceEstimated(source))  // the estimate of this layer's video is the depth layer (far = white)
        return aegl::WithEstimatedDepthCpu(ctx, rec, source,
                                           [&](const aegl::CpuCtx& c) { return aegl::RunReliefCpu(c, a); });
    if (source == aegl::kDepthSrcLayer && !ctx.src2) a.fog_amount = 0.f;  // no Depth layer: no depth, nothing to fog
    return aegl::RunReliefCpu(ctx, a);
}

}  // namespace

int Source(const aegl::Recipe& rec) {
    using namespace fx_z_fog_exp_gen;
    return aegl::DepthSourceOf(rec.v[kParam_DepthSource]);
}

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_z_fog_exp_gen;
    mrd::ReliefArgs a;
    a.mode = 14;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_DepthSmooth], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.depth_invert = rec.v[kParam_InvertDepth] != 0.0 ? 1 : 0;
    for (int c = 0; c < 3; ++c) a.ink[c] = rec.col[kParam_FogColor][c];
    a.fog_amount = (float)(rec.v[kParam_FogAmount] / 100.0);
    a.fog_near = (float)(rec.v[kParam_Near] / 100.0);
    a.fog_kind = 2;
    a.fog_density = std::max((float)rec.v[kParam_Density], 0.f);
    // The estimated plane is the layer's own pixels: smoothing it must repeat its edge pixels, not fade it to 0 past the border
    // (the Depth layer / Layer Brightness sources keep their original fade: projects saved before Depth Source render as they did).
    a.plane_hold = aegl::DepthSourceEstimated(Source(rec)) ? 1 : 0;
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
        aegl::ReliefClip,  // the relief never grows the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_z_fog_exp
