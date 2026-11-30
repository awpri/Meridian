// T7-16 MRD Diffuse Echo — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_diffuse_echo {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_diffuse_echo_gen;
    int n = 0;
    const int ne = std::min(std::max((int)std::lround(rec.v[kParam_Echoes]), 1), std::min(max, 15));
    const int sp = (int)std::lround(rec.v[kParam_EchoFrames]);
    if (sp == 0) return 0;
    for (int k = 1; k <= ne; ++k) off[n++] = sp * k;
    return n;
}

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_diffuse_echo_gen;
    const int d = (int)std::ceil(std::max(rec.v[kParam_Spread], 0.0) * 0.5 * (rec.dsx + rec.dsy) * 15.0) + 2;
    *pad_x = d;
    *pad_y = d;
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
    using namespace fx_diffuse_echo_gen;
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
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    for (int k = 0; k < a.n; ++k) {
        const float r = (float)rec.v[kParam_Spread] * ds * (float)(k + 1);
        const float ang = 6.2831853f * mrd::Hash01((uint32_t)k, 31u, seed);
        const float rad = r * std::sqrt(mrd::Hash01((uint32_t)k, 32u, seed));
        a.f[k].affine = 1;
        a.f[k].m[0] = 1.f; a.f[k].m[1] = 0.f; a.f[k].m[2] = -rad * std::cos(ang);
        a.f[k].m[3] = 0.f; a.f[k].m[4] = 1.f; a.f[k].m[5] = -rad * std::sin(ang);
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
        nullptr,  // other frames may show pixels where this one has none
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_diffuse_echo
