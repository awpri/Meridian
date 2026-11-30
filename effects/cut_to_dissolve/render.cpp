// T8-66 MRD Cut To Dissolve — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_cut_to_dissolve {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_cut_to_dissolve_gen;
    int n = 0;
    (void)max;
    const long cut = std::lround(rec.v[kParam_CutFrame]);
    const long dur = std::max(2L, std::lround(rec.v[kParam_Duration]));
    const long s = cut - dur / 2, e = s + dur;
    if (rec.frame < s || rec.frame >= e) return 0;
    off[n++] = rec.frame < cut ? (int)(cut - rec.frame) : (int)(cut - 1 - rec.frame);
    return n;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_cut_to_dissolve_gen;
    (void)rec;
    return true;
}

}  // namespace

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_cut_to_dissolve_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    a.op = mrd::kToSum;
    a.norm = 1.f;
    const long cut = std::lround(rec.v[kParam_CutFrame]);
    const long dur = std::max(2L, std::lround(rec.v[kParam_Duration]));
    const long s = cut - dur / 2;
    const float m = ((float)(rec.frame - s) + 0.5f) / (float)dur;  // 0 -> 1 across the window
    if (a.n == 1) {
        // Before the cut: the moving old shot fades to the held first new frame;
        // after it: the held last old frame fades out over the moving new shot.
        const float wf = rec.frame < cut ? m : 1.f - m;
        a.cur_w = 1.f - wf;
        for (int c = 0; c < 4; ++c) a.f[0].w[c] = wf;
    } else {
        a.cur_w = 1.f;
        a.mix = 0.f;
    }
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_cut_to_dissolve
