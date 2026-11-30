// T7-14 MRD Reverse — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_reverse {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_reverse_gen;
    int n = 0;
    (void)max;
    const int mode = (int)rec.v[kParam_Mode];
    if (mode == 2 || mode == 3) {
        const long clip = std::lround(rec.v[kParam_ClipLength]);
        const long total = clip > 0 ? clip : (long)rec.total_frames;
        const long src = mode == 2 ? EditReversedFrame(rec.frame, total, std::max(1L, std::lround(rec.v[kParam_EditLength])))
                                   : ClipReversedFrame(rec.frame, total);
        if (src != rec.frame) off[n++] = (int)(src - rec.frame);
        return n;
    }
    const long s = std::lround(std::min(rec.v[kParam_StartFrame], rec.v[kParam_EndFrame]));
    const long e = std::lround(std::max(rec.v[kParam_StartFrame], rec.v[kParam_EndFrame]));
    if (rec.frame < s || rec.frame > e) return 0;
    const long src = s + e - rec.frame;
    if (src != rec.frame) off[n++] = (int)(src - rec.frame);
    return n;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_reverse_gen;
    (void)rec;
    return true;
}

}  // namespace

long EditReversedFrame(long f, long total, long len) {
    if (f < 0 || (total > 0 && f >= total)) return f;  // outside the clip: untouched
    const long k = f / len;
    long piece = len;
    if (total > 0) piece = std::min(len, total - k * len);  // a short last piece reverses within itself
    return k * len + (piece - 1 - (f - k * len));
}

long ClipReversedFrame(long f, long total) {
    if (total < 1 || f < 0 || f >= total) return f;  // unknown duration or outside the clip: untouched
    return total - 1 - f;
}

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_reverse_gen;
    mrd::TimeArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lh = std::max(lh, 1.f);
    (void)lw;
    a.n = rec.n_frames;
    a.op = mrd::kToSum;
    a.cur_w = 0.f;
    a.norm = 1.f;
    a.mix = a.n > 0 ? 1.f : 0.f;  // no other frame: the current one, untouched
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

}  // namespace fx_reverse
