// T8-60 MRD Card Flip — decode + CPU render (motion-transition engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/motion_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_card_flip {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunMotionCpu(ctx, Decode(rec));
}

}  // namespace

mrd::MotionArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_card_flip_gen;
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
    a.comp = mrd::kMoCardA;
    a.statics = 2;
    aegl::MoIdentityKeys(a, 1);
    const double cx = rec.v[kParam_Center], cy = rec.v2[kParam_Center];
    const double rev = rec.v[kParam_Revolutions] * 6.283185307179586;
    const double flip = rec.v[kParam_Flip] * kDeg, tilt = rec.v[kParam_Tilt] * kDeg;
    const double es = std::max(rec.v[kParam_EndScale] / 100.0, 0.0);
    const double shx = rec.v[kParam_ShiftX] / 100.0 * lw, shy = rec.v[kParam_ShiftY] / 100.0 * lh;
    const double f = std::max(rec.v[kParam_CameraDistance], 1.0) * ds;
    aegl::MoFillKeys(a, 0, u, h, pcx, pcy, [&](double uk) {
        const double s = aegl::MoEaseCurve(ease, uk);
        aegl::MoXform x;
        x.ax = cx;
        x.ay = cy;
        x.rot = rev * s;
        x.swivel = flip * s;
        x.tilt = tilt * s;
        x.sx = x.sy = std::max(1.0 + (es - 1.0) * s, 1e-4);
        x.tx = shx * s;
        x.ty = shy * s;
        x.focal = f;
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

}  // namespace fx_card_flip
