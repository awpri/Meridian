// MRD Depth Estimate — frames hook + decode + pad + CPU render (depth estimation engine, mrd/depth.h).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/depth_effect.h"
#include "aegl/depth_source.h"
#include "effect_gen.h"

namespace fx_depth_estimate {
namespace {

int Radius(const aegl::Recipe& rec) {
    using namespace fx_depth_estimate_gen;
    return std::min(std::max((int)std::lround(rec.v[kParam_TemporalFrames]), 0), 3);
}

// The neighbouring frames the estimate averages and measures parallax against.
int Frames(const aegl::Recipe& rec, int* off, int max) { return aegl::DepthFrameOffsets(Radius(rec), off, max); }

// The estimate needs every frame whole (the grid and the row statistics never depend on the ROI).
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const aegl::DepthEstimator est(Source(rec));
    return aegl::RunDepthCpu(ctx, Decode(rec), est.Cpu());
}

}  // namespace

// Method popup (1-based): 1 = Classic, 2 = AI -> the shared Depth Source values (aegl/depth_source.h).
int Source(const aegl::Recipe& rec) {
    using namespace fx_depth_estimate_gen;
    return (int)rec.v[kParam_Method] == 2 ? aegl::kDepthSrcAI : aegl::kDepthSrcClassic;
}

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::DepthArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_depth_estimate_gen;
    mrd::DepthArgs a;
    aegl::DepthGeometry(a, rec, Radius(rec));
    a.prior = (float)(rec.v[kParam_GroundPrior] / 100.0);
    a.horizon = rec.v[kParam_AutoHorizon] != 0.0 ? -1.f : (float)(rec.v[kParam_Horizon] / 100.0);
    a.atmosphere = (float)(rec.v[kParam_Atmosphere] / 100.0);
    a.sharpness = (float)(rec.v[kParam_Sharpness] / 100.0);
    a.parallax = (float)(rec.v[kParam_Parallax] / 100.0);
    // Smoothing 0..100 -> the guided filter's regularization 0.0005 .. 0.128 (crisp edge following .. soft).
    a.edge = 0.0005f * std::pow(256.f, (float)(rec.v[kParam_Smoothing] / 100.0));
    a.near_is_white = (int)rec.v[kParam_NearIs] == 2 ? 1 : 0;
    a.contrast = (float)rec.v[kParam_Contrast];
    a.gamma = (float)rec.v[kParam_Gamma];
    a.show = (int)rec.v[kParam_Show] == 2 ? 1 : 0;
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
        aegl::WarpClip,  // the map never grows the layer
        nullptr,         // time_varying
    };
    return h;
}

}  // namespace fx_depth_estimate
