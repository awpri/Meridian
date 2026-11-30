// T8-62 MRD Strip Slide Transition — decode + CPU render (motion-transition engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/motion_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_strip_slide_transition {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunMotionCpu(ctx, Decode(rec));
}

}  // namespace

mrd::MotionArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_strip_slide_transition_gen;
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
    a.mode = mrd::kMoStrips;
    a.comp = mrd::kMoCardA;
    a.statics = 2;
    const double th = rec.v[kParam_Direction] * kDeg;
    const double dx = std::sin(th), dy = std::cos(th);
    a.p[0] = (float)dx;
    a.p[1] = (float)dy;
    a.p[2] = (float)std::max(rec.v[kParam_StripWidth] * ds, 1.0);
    a.p[3] = (float)pcx;
    a.p[4] = (float)pcy;
    a.p[5] = (float)u;
    a.p[6] = (float)h;
    a.p[7] = (float)std::min(std::max(rec.v[kParam_Stagger] / 100.0, 0.0), 0.95);
    a.p[8] = (float)(std::fabs(dx) * lw + std::fabs(dy) * lh + 2.0);
    const double ext = 0.5 * (std::fabs(dy) * lw + std::fabs(dx) * lh);
    const double k0 = std::floor(-ext / a.p[2]);
    a.p[9] = (float)k0;
    a.p[10] = (float)(std::floor(ext / a.p[2]) - k0);
    a.i[0] = std::min(std::max((int)rec.v[kParam_Order], 1), 5);
    a.i[1] = std::min(std::max((int)rec.v[kParam_Slide], 1), 3);
    a.ease = std::min(std::max((int)rec.v[kParam_Easing], 1), 4);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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

}  // namespace fx_strip_slide_transition
