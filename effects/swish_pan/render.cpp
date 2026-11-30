// T8-64 MRD Swish Pan — decode + CPU render (motion-transition engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/motion_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_swish_pan {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunMotionCpu(ctx, Decode(rec));
}

}  // namespace

mrd::MotionArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_swish_pan_gen;
    mrd::MotionArgs a;
    const double u = std::min(std::max(rec.v[kParam_Progress] / 100.0, 0.0), 1.0);
    aegl::MoFrame(a, rec);
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    const double lw = a.lw, lh = a.lh;
    const double pcx = 0.5 * lw, pcy = 0.5 * lh;
    const double kDeg = 0.017453292519943295;
    (void)ds;
    (void)pcx;
    (void)pcy;
    (void)kDeg;
    const double h = aegl::MoShutterHalf(u, rec.v[kParam_MotionBlur] / 100.0);
    a.samples = h > 0.0 ? std::min(std::max((int)(rec.v[kParam_BlurSamples] + 0.5), 1), mrd::kMotionMaxSamples) : 1;
    const int ease = std::min(std::max((int)rec.v[kParam_Easing], 1), 5);
    a.mode = mrd::kMoTransform;
    a.comp = mrd::kMoSum;
    const double th = rec.v[kParam_Direction] * kDeg;
    const double dx = std::sin(th), dy = std::cos(th);
    const double d = (std::fabs(dx) * lw + std::fabs(dy) * lh) * (1.0 + std::max(rec.v[kParam_Gap], 0.0) / 100.0);
    aegl::MoFillKeys(a, 0, u, h, pcx, pcy, [&](double uk) {
        const double s = aegl::MoEaseCurve(ease, uk);
        aegl::MoXform x;
        x.tx = dx * d * s;
        x.ty = dy * d * s;
        return x;
    });
    aegl::MoFillKeys(a, 1, u, h, pcx, pcy, [&](double uk) {
        const double s = aegl::MoEaseCurve(ease, uk);
        aegl::MoXform x;
        x.tx = -dx * d * (1.0 - s);
        x.ty = -dy * d * (1.0 - s);
        return x;
    });
    aegl::MoEnds(a, u);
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
        nullptr,  // clipping would drop the B side
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_swish_pan
