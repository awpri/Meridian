// T7-17 MRD Feedback — frames hook + decode + CPU render (time engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/time_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_feedback {
namespace {

// The input frames this TimeOp reads, as offsets (frames) from the current one.
int Frames(const aegl::Recipe& rec, int* off, int max) {
    using namespace fx_feedback_gen;
    int n = 0;
    const int ne = std::min(std::max((int)std::lround(rec.v[kParam_Echoes]), 1), std::min(max, 15));
    const int sp = (int)std::lround(rec.v[kParam_EchoFrames]);
    if (sp == 0) return 0;
    for (int k = 1; k <= ne; ++k) off[n++] = sp * k;
    return n;
}

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_feedback_gen;
    (void)rec;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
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
    using namespace fx_feedback_gen;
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
    const int dist = std::min(std::max((int)rec.v[kParam_Distortion], 1), 3);  // 1 none, 2 bubble, 3 lens
    a.lens_on = dist == 3 && rec.has_input2 ? 1 : 0;
    a.cur_w = start;
    float wsum = start, wk = start;
    for (int k = 0; k < a.n; ++k) {
        wk *= decay;
        for (int c = 0; c < 4; ++c) a.f[k].w[c] = wk;
        wsum += wk;
    }
    a.norm = op == 5 ? (wsum > 1e-6f ? 1.f / wsum : 0.f) : 1.f;
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    const double cx = rec.v[kParam_Center], cy = rec.v2[kParam_Center];
    const double z = std::max(rec.v[kParam_Zoom] / 100.0, 0.01), th = rec.v[kParam_Rotate] * 0.017453292519943295;
    const double dx = rec.v[kParam_DriftX] * ds, dy = rec.v[kParam_DriftY] * ds;
    for (int k = 0; k < a.n; ++k) {
        // Echo k is transformed k+1 times: p' = C + Z^j R(j th) (p - C) + j D;
        // the tap inverts it: s = C + R(-j th) (p - C - j D) / Z^j.
        const double j = (double)(k + 1);
        const double s = 1.0 / std::pow(z, j), c = std::cos(-j * th) * s, sn = std::sin(-j * th) * s;
        const double tx = cx + j * dx, ty = cy + j * dy;
        a.f[k].affine = 1;
        a.f[k].m[0] = (float)c;
        a.f[k].m[1] = (float)-sn;
        a.f[k].m[2] = (float)(cx - c * tx + sn * ty);
        a.f[k].m[3] = (float)sn;
        a.f[k].m[4] = (float)c;
        a.f[k].m[5] = (float)(cy - sn * tx - c * ty);
        // Echo k is distorted k + 1 times: the bubble repeats, the lens displacement adds up.
        if (dist == 2) {
            a.f[k].bub = (float)std::min(std::max(rec.v[kParam_Bubble] / 100.0, 0.0), 0.95);
            a.f[k].bub_n = k + 1;
            a.f[k].bub_cx = (float)cx;
            a.f[k].bub_cy = (float)cy;
            a.f[k].bub_r = (float)std::max(rec.v[kParam_BubbleSize] / 100.0 * 0.5 * a.lh, 1.0);
        } else if (a.lens_on) {
            a.f[k].lens = (float)(rec.v[kParam_LensAmount] * ds * j);
        }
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

}  // namespace fx_feedback
