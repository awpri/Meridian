// T1-08 MRD Z Defocus — decode + pad + CPU render (relief engine, mode 15; the depth estimation engine for Depth Source = Estimated).
#include "render.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "aegl/depth_source.h"
#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_z_defocus {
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
    if (aegl::DepthSourceEstimated(source))  // the estimate of this layer's video is the relief map (far = white)
        return aegl::WithEstimatedDepthCpu(ctx, rec, source,
                                           [&](const aegl::CpuCtx& c) { return aegl::RunReliefCpu(c, a); });
    if (source == aegl::kDepthSrcLayer && !ctx.src2) a.zmax = 0.f;  // no Depth layer: no depth, nothing to defocus
    return aegl::RunReliefCpu(ctx, a);
}

}  // namespace

int Source(const aegl::Recipe& rec) {
    using namespace fx_z_defocus_gen;
    return aegl::DepthSourceOf(rec.v[kParam_DepthSource]);
}

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_z_defocus_gen;
    mrd::ReliefArgs a;
    a.mode = 15;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_DepthSmooth], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.depth_invert = (int)rec.v[kParam_DepthIs] == 2 ? 1 : 0;  // plane luma 1 = far
    a.zfocus = (float)(rec.v[kParam_FocusDepth] / 100.0);
    a.zdof = (float)(rec.v[kParam_DepthOfField] / 200.0);    // half width
    a.zrange = (float)(rec.v[kParam_BlurFalloff] / 100.0);
    a.zmax = std::min(std::max((float)rec.v[kParam_MaxBlur], 0.f) * ds, 48.f);  // render px
    a.bd = (int)std::ceil(a.zmax) + 2;
    a.samples = std::min(std::max((int)(rec.v[kParam_Samples] + 0.5), 4), 512);
    a.zshow = (int)rec.v[kParam_Show];
    for (int c = 0; c < 3; ++c) a.ink[c] = rec.col[kParam_ZoneColor][c];
    const int bl = (int)(rec.v[kParam_IrisBlades] + 0.5);
    a.zkind = bl < 3 ? 2 : 3;
    a.zblades = bl;
    a.zrot = (float)(rec.v[kParam_IrisRotation] * 0.017453292519943295);
    a.zgamma = std::max((float)rec.v[kParam_Gamma], 1.f);
    // The estimated plane is the layer's own pixels: smoothing it must repeat its edge pixels, not fade it to 0 past the
    // border (a far plane then crosses the focus value and a ring comes into focus along the frame). The Depth layer /
    // Layer Brightness sources keep their original fade unless Extend Depth Edges is on (projects saved before it render as
    // they did).
    a.plane_hold = aegl::DepthSourceEstimated(Source(rec)) || rec.v[kParam_ExtendDepthEdges] != 0.0 ? 1 : 0;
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

}  // namespace fx_z_defocus
