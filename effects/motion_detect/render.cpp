// T7-09 MRD Motion Detect — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_motion_detect {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_motion_detect_gen;
    int n = 0;
    (void)max;
    static const int kOff[4] = {-1, -2, -4, 1};
    off[n++] = kOff[std::min(std::max((int)rec.v[kParam_CompareWith], 1), 4) - 1];
    return n;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeCpu(ctx, Decode(rec));
}

}  // namespace

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_motion_detect_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    a.op = mrd::kToDiff;
    for (int k = 0; k < a.n; ++k) a.f[k].w[0] = 1.f;
    a.thr = (float)(rec.v[kParam_Threshold] / 100.0);
    a.soft = std::max((float)(rec.v[kParam_Softness] / 100.0), 1e-4f);
    a.out_mode = std::min(std::max((int)rec.v[kParam_Output] - 1, 0), 2);
    for (int c = 0; c < 3; ++c) a.tint[c] = rec.col[kParam_HighlightColor][c];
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
        nullptr,  // other frames may show pixels where this one has none
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_motion_detect
