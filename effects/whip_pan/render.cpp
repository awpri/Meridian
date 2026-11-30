// T8-65 MRD Whip Pan — decode + CPU render (motion-transition engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/motion_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_whip_pan {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunMotionCpu(ctx, Decode(rec));
}

}  // namespace

mrd::MotionArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_whip_pan_gen;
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
    const double dw = std::min(std::max(rec.v[kParam_DissolveWidth] / 100.0, 0.0), 1.0);
    if (dw > 0.0) {
        const double v = std::min(std::max((u - 0.5 + 0.5 * dw) / dw, 0.0), 1.0);
        a.mix = (float)(v * v * (3.0 - 2.0 * v));
    } else {
        a.mix = u >= 0.5 ? 1.f : 0.f;
    }
    a.mode = mrd::kMoTransform;
    a.comp = mrd::kMoDissolve;
    const double rot = rec.v[kParam_Rotate] * kDeg;
    const double shx = rec.v[kParam_ShiftX] / 100.0 * lw, shy = rec.v[kParam_ShiftY] / 100.0 * lh;
    const double scl = std::max(rec.v[kParam_Scale] / 100.0, 1e-3);
    auto xf = [&](double amt) {
        aegl::MoXform x;
        x.ax = pcx;
        x.ay = pcy;
        x.rot = rot * amt;
        x.tx = shx * amt;
        x.ty = shy * amt;
        x.sx = x.sy = std::max(std::pow(scl, amt), 1e-4);
        return x;
    };
    const int whip = (int)rec.v[kParam_Whip];
    if (whip == 3) {
        a.statics |= 1;
        aegl::MoIdentityKeys(a, 0);
    } else {
        aegl::MoFillKeys(a, 0, u, h, pcx, pcy, [&](double uk) { return xf(aegl::MoEaseCurve(ease, uk)); });
    }
    if (whip == 2) {
        a.statics |= 2;
        aegl::MoIdentityKeys(a, 1);
    } else {
        aegl::MoFillKeys(a, 1, u, h, pcx, pcy, [&](double uk) { return xf(aegl::MoEaseCurve(ease, uk) - 1.0); });
    }
    const double sl = std::sqrt(shx * shx + shy * shy);
    const double k = rec.v[kParam_RgbSplit] * ds * std::sin(3.141592653589793 * u);
    a.split_x = (float)(sl > 1e-6 ? k * shx / sl : k);
    a.split_y = (float)(sl > 1e-6 ? k * shy / sl : 0.0);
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

}  // namespace fx_whip_pan
