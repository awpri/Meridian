// T7-15 MRD Echo — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_echo {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_echo_gen;
    int n = 0;
    const int ne = std::min(std::max((int)std::lround(rec.v[kParam_Echoes]), 1), std::min(max, 15));
    const int sp = (int)std::lround(rec.v[kParam_EchoFrames]);
    if (sp == 0) return 0;
    for (int k = 1; k <= ne; ++k) off[n++] = sp * k;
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
    using namespace fx_echo_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    const int op = std::min(std::max((int)rec.v[kParam_Operator], 1), 5);
    static const int kOps[5] = {mrd::kToSum, mrd::kToScreen, mrd::kToMax, mrd::kToBehind, mrd::kToSum};
    a.op = kOps[op - 1];
    const float start = (float)(rec.v[kParam_StartingIntensity] / 100.0);
    const float decay = (float)(rec.v[kParam_Decay] / 100.0);
    a.cur_w = start;
    float wsum = start, wk = start;
    for (int k = 0; k < a.n; ++k) {
        wk *= decay;
        for (int c = 0; c < 4; ++c) a.f[k].w[c] = wk;
        wsum += wk;
    }
    a.norm = op == 5 ? (wsum > 1e-6f ? 1.f / wsum : 0.f) : 1.f;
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

}  // namespace fx_echo
