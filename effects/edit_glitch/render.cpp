// T7-13 MRD Edit Glitch — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_edit_glitch {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_edit_glitch_gen;
    int n = 0;
    (void)max;
    const long len = std::max(1L, std::lround(rec.v[kParam_SegmentLength]));
    const long seg = (long)std::floor((double)rec.frame / (double)len);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    if ((int)rec.v[kParam_Mode] == 2) {
        const long clip = std::lround(rec.v[kParam_ClipLength]);
        const long src = ShuffledFrame(rec.frame, clip > 0 ? clip : (long)rec.total_frames, len, seed);
        if (src != rec.frame) off[n++] = (int)(src - rec.frame);
        return n;
    }
    if (mrd::Hash01((uint32_t)seg, 21u, seed) >= (float)(rec.v[kParam_Probability] / 100.0)) return 0;
    const int range = std::max(1, (int)std::lround(rec.v[kParam_ShuffleRange]));
    long d = (long)std::lround((2.0 * mrd::Hash01((uint32_t)seg, 22u, seed) - 1.0) * range);
    if (d == 0) d = mrd::Hash01((uint32_t)seg, 23u, seed) < 0.5f ? -1 : 1;
    off[n++] = (int)(d * len);
    return n;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunTimeCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_edit_glitch_gen;
    (void)rec;
    return true;
}

}  // namespace

long ShuffledFrame(long f, long total, long len, uint32_t seed) {
    if (total < 1 || total > (1L << 30) || f < 0 || f >= total) return f;  // outside the clip: untouched
    const long pieces = (total + len - 1) / len;
    const long k = f / len;
    const long s = (long)mrd::ShuffleIndex((uint32_t)k, (uint32_t)pieces, seed ^ 0x51ED270Bu);
    const long piece_len = std::min(len, total - s * len);  // the last piece may be short: loop it
    return s * len + (f - k * len) % piece_len;
}

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::TimeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_edit_glitch_gen;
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

}  // namespace fx_edit_glitch
