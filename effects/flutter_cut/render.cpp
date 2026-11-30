// T8-72 MRD Flutter Cut — decode + CPU render (motion-transition engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/motion_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_flutter_cut {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunMotionCpu(ctx, Decode(rec));
}

}  // namespace

mrd::MotionArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_flutter_cut_gen;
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
    const int n = std::min(std::max((int)(rec.v[kParam_Cuts] + 0.5), 1), 1000);
    const double w = std::pow(u, std::pow(2.0, -rec.v[kParam_CutChange] / 50.0));
    const double kf = w * n;
    const int k = std::min((int)std::floor(kf), n - 1);
    const double f = kf - k;
    const bool showB = f >= 1.0 - (k + 0.5) / n;
    a.comp = showB ? mrd::kMoCopyB : mrd::kMoCopyA;
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    if (showB && mrd::Hash01((uint32_t)k, seed, 0x3C6EF372u) < (float)(rec.v[kParam_FlashFrames] / 100.0)) {
        int t = (int)rec.v[kParam_FlashType];
        if (t == 3) t = mrd::Hash01((uint32_t)k, seed, 0x297A2D39u) < 0.5f ? 1 : 2;
        a.comp = t == 1 ? mrd::kMoColor : mrd::kMoInvertB;
        for (int c = 0; c < 3; ++c) a.p[c] = rec.col[kParam_FlashColor][c];
    }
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

}  // namespace fx_flutter_cut
