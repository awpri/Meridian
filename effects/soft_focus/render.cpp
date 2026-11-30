// T1-06 MRD Soft Focus — decode + pad + CPU render (per-channel separable blur engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/chanblur_effect.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_soft_focus {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::ChanBlurArgs a = Decode(rec);
    *pad_x = a.rx;
    *pad_y = a.ry;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_soft_focus_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunChanBlurCpu(ctx, Decode(rec));
}

// Support radius over the four slots.
int Radius(const float* w, int filter) {
    int r = 0;
    for (int c = 0; c < 4; ++c) r = std::max(r, mrd::BlurSupportRadius(w[c], (mrd::BlurFilter)filter));
    return r;
}

}  // namespace

mrd::ChanBlurArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_soft_focus_gen;
    mrd::ChanBlurArgs a;
    a.edge = rec.v[kParam_RepeatEdgePixels] != 0.0 ? mrd::WarpEdge::Hold : mrd::WarpEdge::Transparent;
    a.filter = (int)rec.v[kParam_Filter];
    a.pre = mrd::kCbPrePremultiply;
    a.post = mrd::kCbPostUnpremultiply;
    a.combine = mrd::kCbCombineSoftFocus;
    const float w = (float)rec.v[kParam_BlurWidth];
    for (int c = 0; c < 4; ++c) {
        a.wx[c] = w * rec.dsx;
        a.wy[c] = w * rec.dsy;
    }
    const double thr = rec.v[kParam_BloomThreshold] / 100.0;
    a.q[2] = (float)(rec.v[kParam_Mix] / 100.0);
    a.q[3] = (float)thr;
    a.q[4] = (float)(rec.v[kParam_Bloom] / 100.0 / std::max(1.0 - thr, 0.01));
    a.rx = Radius(a.wx, a.filter);
    a.ry = Radius(a.wy, a.filter);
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
        Clip,  // Repeat Edge Pixels keeps the result on the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_soft_focus
