// T8-70 MRD Parallax Strips — decode + CPU render (motion-transition engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/motion_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_parallax_strips {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunMotionCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_parallax_strips_gen;
    return rec.v[kParam_DriftSpeed] != 0.0;
}

}  // namespace

mrd::MotionArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_parallax_strips_gen;
    mrd::MotionArgs a;
    const double u = std::min(std::max(rec.v[kParam_Amount] / 100.0, 0.0), 1.0);
    aegl::MoFrame(a, rec);
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    const double lw = a.lw, lh = a.lh;
    const double pcx = 0.5 * lw, pcy = 0.5 * lh;
    const double kDeg = 0.017453292519943295;
    (void)ds;
    (void)pcx;
    (void)pcy;
    (void)kDeg;
    a.mode = mrd::kMoParallax;
    a.comp = mrd::kMoCardA;
    const double th = rec.v[kParam_Direction] * kDeg;
    a.p[0] = (float)std::sin(th);
    a.p[1] = (float)std::cos(th);
    a.p[2] = (float)std::max(rec.v[kParam_StripSize] * ds, 2.0);
    a.p[3] = (float)pcx;
    a.p[4] = (float)pcy;
    a.p[5] = (float)u;
    a.p[7] = (float)(rec.v[kParam_Shift] * ds);
    a.p[8] = (float)std::min(std::max(rec.v[kParam_Refraction] / 100.0, -0.9), 0.9);
    a.p[11] = (float)std::min(std::max(rec.v[kParam_Stagger] / 100.0, 0.0), 0.95);
    a.p[12] = (float)std::max(rec.v[kParam_Highlight] / 100.0, 0.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.i[0] = 0;
    a.p[6] = (float)((rec.v[kParam_Drift] + rec.v[kParam_DriftSpeed] * rec.time_sec) * ds);
    a.p[9] = (float)std::min(std::max(rec.v[kParam_StripWidth] / 100.0, 0.0), 1.0);
    a.p[10] = (float)std::min(std::max(rec.v[kParam_Density] / 100.0, 0.0), 1.0);
    (void)u;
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
        nullptr,  // the strips never leave the layer
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_parallax_strips
