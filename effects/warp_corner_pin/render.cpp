// T3-08 MRD Corner Pin — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_corner_pin {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_corner_pin_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::HomographyWarpRender<mrd::Px8>, mrd::HomographyWarpRender<mrd::Px16>,
                            mrd::HomographyWarpRender<mrd::PxF>);
}

}  // namespace

mrd::HomographyWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_corner_pin_gen;
    mrd::HomographyWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    float fw, fh;
    aegl::WarpLayerDims(rec, &fw, &fh);
    // Unit square -> pinned quad (UL, UR, LR, LL), then source px -> unit.
    const double q[8] = {rec.v[kParam_UpperLeft], rec.v2[kParam_UpperLeft],
                         rec.v[kParam_UpperRight], rec.v2[kParam_UpperRight],
                         rec.v[kParam_LowerRight], rec.v2[kParam_LowerRight],
                         rec.v[kParam_LowerLeft], rec.v2[kParam_LowerLeft]};
    double m[9], mi[9], inv[9] = {0};
    bool ok = mrd::SquareToQuad(q, m) && mrd::Invert3x3(m, mi);
    if (ok) {
        // inv = diag(fw, fh, 1) * m^-1  (output layer px -> source layer px)
        for (int c = 0; c < 3; ++c) {
            inv[c] = mi[c] * fw;
            inv[3 + c] = mi[3 + c] * fh;
            inv[6 + c] = mi[6 + c];
        }
    }
    // Normalize by the largest element (scale-invariant; keeps float range sane).
    double mx = 0.0;
    for (int i = 0; i < 9; ++i) mx = std::fabs(inv[i]) > mx ? std::fabs(inv[i]) : mx;
    if (ok && mx > 0.0) {
        for (int i = 0; i < 9; ++i) a.h[i] = (float)(inv[i] / mx);
    } else {
        for (int i = 0; i < 9; ++i) a.h[i] = 0.f;  // degenerate: w = 0 -> transparent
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
        aegl::WarpClip,  // warps never grow the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_warp_corner_pin
