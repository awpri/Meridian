// T2-09 MRD Z Glow — decode + pad + CPU render (glow-family engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/depth_source.h"
#include "aegl/glowfx_effect.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_z_glow {
namespace {

// Frames besides the current one: only the estimate looks at other times.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    return aegl::DepthSourceFrames(Source(rec), aegl::kDepthEstimateRadius, off, max);
}

// The glow's apron; with an estimated depth the checkout grows to the whole layer (the estimate needs every frame whole,
// mrd/depth.h) while the OUTPUT still grows only by the glow's apron (Grow).
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    aegl::GlowPad(Decode(rec), pad_x, pad_y);
    aegl::DepthSourcePad(rec, Source(rec), pad_x, pad_y);
}

void Grow(const aegl::Recipe& rec, int* grow_x, int* grow_y) { aegl::GlowPad(Decode(rec), grow_x, grow_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::GlowFxArgs a = Decode(rec);
    const int source = Source(rec);
    if (aegl::DepthSourceEstimated(source))  // the estimate of this layer's video is the depth layer (far = white)
        return aegl::WithEstimatedDepthCpu(ctx, rec, source,
                                           [&](const aegl::CpuCtx& c) { return aegl::RunGlowFxCpu(c, a); });
    if (source == aegl::kDepthSrcLayer && !ctx.src2) a.c[0] = 0.f;  // no Depth layer: no depth, nothing to glow
    return aegl::RunGlowFxCpu(ctx, a);
}

// Scale s gets widths (render px) per slot; the engine picks direct or
// pyramid and fills radii / apron.
[[maybe_unused]] void SetScale(mrd::GlowFxArgs& a, int s, const float wx[4], const float wy[4], float g) {
    mrd::GlowSetScale(a, s, wx, wy, g);
}

// One scale with the same width on every slot (full-res px -> render px).
[[maybe_unused]] void UniformScale(mrd::GlowFxArgs& a, const aegl::Recipe& rec, int s, double width, float g) {
    const float wx[4] = {(float)(width * rec.dsx), (float)(width * rec.dsx), (float)(width * rec.dsx),
                          (float)(width * rec.dsx)};
    const float wy[4] = {(float)(width * rec.dsy), (float)(width * rec.dsy), (float)(width * rec.dsy),
                          (float)(width * rec.dsy)};
    SetScale(a, s, wx, wy, g);
}

}  // namespace

int Source(const aegl::Recipe& rec) {
    using namespace fx_z_glow_gen;
    return aegl::DepthSourceOf(rec.v[kParam_DepthSource]);
}

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::GlowFxArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_z_glow_gen;
    mrd::GlowFxArgs a;
    aegl::FillGlowPlacement(a, rec);
    a.extract = mrd::kGxHighlights;
    a.e[0] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.e[1] = (float)(rec.v[kParam_Knee] / 100.0);
    a.e[3] = rec.col[kParam_GlowColor][0];
    a.e[4] = rec.col[kParam_GlowColor][1];
    a.e[5] = rec.col[kParam_GlowColor][2];
    const int n = std::min(std::max((int)(rec.v[kParam_DepthLayers] + 0.5), 2), 4);
    a.zlayers = n;
    a.nscales = n;
    a.depth_invert = (int)rec.v[kParam_DepthIs] == 2 ? 1 : 0;  // plane luma 1 = far
    a.znear = (float)(rec.v[kParam_NearDepth] / 100.0);
    a.zfar = (float)(rec.v[kParam_FarDepth] / 100.0);
    const double mr = std::max(rec.v[kParam_WidthRed], 0.0) / 100.0;
    const double mg = std::max(rec.v[kParam_WidthGreen], 0.0) / 100.0;
    const double mb = std::max(rec.v[kParam_WidthBlue], 0.0) / 100.0;
    const double ma = std::max(mr, std::max(mg, mb));  // coverage spreads as far as the widest channel
    for (int s = 0; s < n; ++s) {
        const double z = (double)s / (double)(n - 1);
        const double w = std::max(rec.v[kParam_WidthNear] + (rec.v[kParam_WidthFar] - rec.v[kParam_WidthNear]) * z, 0.0);
        const double b = rec.v[kParam_BrightNear] + (rec.v[kParam_BrightFar] - rec.v[kParam_BrightNear]) * z;
        const float wx[4] = {(float)(w * mr * rec.dsx), (float)(w * mg * rec.dsx), (float)(w * mb * rec.dsx),
                              (float)(w * ma * rec.dsx)};
        const float wy[4] = {(float)(w * mr * rec.dsy), (float)(w * mg * rec.dsy), (float)(w * mb * rec.dsy),
                              (float)(w * ma * rec.dsy)};
        SetScale(a, s, wx, wy, (float)(std::max(b, 0.0) / 100.0));
    }
    a.composite = (int)rec.v[kParam_Blend] == 2 ? mrd::kGcScreen : mrd::kGcAdd;
    a.c[0] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.c[9] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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
        nullptr,  // clip_output_to_input
        nullptr,  // time_varying
        Grow,     // the output grows by the glow's apron only, whatever the checkout
    };
    return h;
}

}  // namespace fx_z_glow
