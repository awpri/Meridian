// T7-08 MRD Stabilize — frames hook + decode + CPU render (stabilization v1 / v2).
// Motion Source: Live matches the neighbor frames at every render (the original behavior); Analyzed reads the path
// from the analysis (analysis.cpp, PreRender) when it is valid for this frame and renders on it (StabArgs::preset).
// The neighbor frames are still checked out then: a frame whose picture no longer matches the signature the analysis
// stored for it (other footage under the same effect) is matched live from them, on the CPU and on the device alike.
#include "render.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "aegl/stab_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_stabilize {
namespace {

// Global pad: every frame is checked out whole (the match is ROI-independent).
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunStabCpu(ctx, Decode(rec));
}

// The frames hook: the Live neighbors in both motion sources (Analyzed needs them as the fallback).
int Frames(const aegl::Recipe& rec, int* off, int max) { return Neighbors(rec, off, max); }

// Live: the output follows from the neighbor frames the host checks out (it keys its cache on them). Analyzed and
// serving this frame: it follows from the current frame, the params and the stored path of THIS frame, which differs
// from frame to frame even where the picture does not: the frame time is part of the key.
bool TimeVarying(const aegl::Recipe& rec) { return rec.an_state == kAnActive; }

}  // namespace

// Neighbors -K..-1 (and 1..K when centered), K = Smoothing.
int Neighbors(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_stabilize_gen;
    const int K = std::min(std::max((int)std::lround(rec.v[kParam_Smoothing]), 1), 8);
    const bool centered = (int)rec.v[kParam_Window] != 2;
    int n = 0;
    for (int k = -K; k <= (centered ? K : -1) && n < max; ++k)
        if (k != 0) off[n++] = k;
    return n;
}

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::StabArgs Settings(const aegl::Recipe& rec) {
    using namespace fx_stabilize_gen;
    mrd::StabArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lw = std::max((int)lw, 1);
    a.lh = std::max((int)lh, 1);
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    a.cur_w = 1.f;
    a.r = std::min((int)std::ceil(std::max(rec.v[kParam_SearchRange], 0.0) * ds), mrd::kStabMaxRadius);
    a.gx = GridX(rec);
    a.gy = GridY(rec);
    a.subpixel = rec.v[kParam_Subpixel] != 0.0 ? 1 : 0;
    a.amount = (float)(rec.v[kParam_Correction] / 100.0);
    a.max_corr = (float)(std::max(rec.v[kParam_MaxCorrection], 0.0) * ds);
    a.zoom = (float)(std::max(rec.v[kParam_Zoom], 1.0) / 100.0);
    a.edge = (int)rec.v[kParam_Edges] == 2 ? 4 : 1;  // WarpEdge Hold : Transparent
    a.motion = MotionMode(rec);
    return a;
}

// Triangle path weights: frame k counts (K + 1 - |k|) / (K + 1), the current one 1.
void Weights(const aegl::Recipe& rec, const int* off, int n, mrd::StabArgs* a) {
    using namespace fx_stabilize_gen;
    const int K = std::min(std::max((int)std::lround(rec.v[kParam_Smoothing]), 1), 8);
    a->n = std::min(n, mrd::kTimeMaxFrames);
    for (int k = 0; k < a->n; ++k) {
        const int o = std::abs(off[k]);
        a->w[k] = o <= K ? (float)(K + 1 - o) / (float)(K + 1) : 0.f;
    }
}

int GridX(const aegl::Recipe& rec) {
    const int acc = (int)rec.v[fx_stabilize_gen::kParam_Accuracy];
    return acc == 1 ? 12 : (acc == 3 ? mrd::kStabMaxGrid : 24);
}

int GridY(const aegl::Recipe& rec) {
    const int acc = (int)rec.v[fx_stabilize_gen::kParam_Accuracy];
    return acc == 1 ? 8 : (acc == 3 ? 32 : 16);
}

int MotionMode(const aegl::Recipe& rec) { return (int)rec.v[fx_stabilize_gen::kParam_Motion] == 2 ? 2 : 1; }

mrd::StabArgs Decode(const aegl::Recipe& rec) {
    mrd::StabArgs a = Settings(rec);
    Weights(rec, rec.frame_offset, rec.n_frames, &a);
    if (rec.an_state == kAnActive) {  // the analysis' path for this frame (render px), verified against its signature
        a.preset = 1;
        a.pre_mx = rec.an[0];
        a.pre_my = rec.an[1];
        a.pre_a = rec.an[2];
        a.pre_b = rec.an[3];
        a.sig_check = 1;
        std::memcpy(a.sig, rec.an_bytes, sizeof a.sig);
    }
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
        aegl::WarpClip,  // a move never grows the layer
        TimeVarying,
    };
    return h;
}

}  // namespace fx_stabilize
