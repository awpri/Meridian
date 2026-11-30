// T1-17 MRD Temporal Denoise — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_temporal_denoise {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_temporal_denoise_gen;
    int n = 0;
    const int R = std::min(std::max((int)std::lround(rec.v[kParam_Radius]), 1), std::min(max / 2, 8));
    for (int o = -R; o <= R; ++o)
        if (o != 0) off[n++] = o;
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
    using namespace fx_temporal_denoise_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    a.op = mrd::kToBilateral;
    a.thr = (float)(std::max(rec.v[kParam_Tolerance], 0.1) / 100.0);
    int maxabs = 1;
    for (int k = 0; k < a.n; ++k) maxabs = std::max(maxabs, std::abs(rec.frame_offset[k]));
    const bool tri = (int)rec.v[kParam_Weighting] == 2;
    a.cur_w = 1.f;
    for (int k = 0; k < a.n; ++k) {
        const float wk = tri ? 1.f - (float)std::abs(rec.frame_offset[k]) / (float)(maxabs + 1) : 1.f;
        for (int c = 0; c < 4; ++c) a.f[k].w[c] = wk;
    }
    a.mix = (float)(rec.v[kParam_Amount] / 100.0);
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

}  // namespace fx_temporal_denoise
