// T7-03 MRD Time Average — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_time_average {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_time_average_gen;
    int n = 0;
    const int total = std::min(std::max((int)std::lround(rec.v[kParam_Frames]), 2), std::min(max, 15) + 1);
    const int win = (int)rec.v[kParam_Window];
    const int lo = win == 1 ? -(total - 1) : (win == 3 ? 0 : -((total - 1) / 2));
    for (int k = 0; k < total; ++k) {
        const int o = lo + k;
        if (o != 0) off[n++] = o;
    }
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
    using namespace fx_time_average_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    a.op = mrd::kToSum;
    int maxabs = 1;
    for (int k = 0; k < a.n; ++k) maxabs = std::max(maxabs, std::abs(rec.frame_offset[k]));
    const bool tri = (int)rec.v[kParam_Weighting] == 2;
    a.cur_w = 1.f;
    float wsum = 1.f;
    for (int k = 0; k < a.n; ++k) {
        const float wk = tri ? 1.f - (float)std::abs(rec.frame_offset[k]) / (float)(maxabs + 1) : 1.f;
        for (int c = 0; c < 4; ++c) a.f[k].w[c] = wk;
        wsum += wk;
    }
    a.norm = 1.f / wsum;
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

}  // namespace fx_time_average
