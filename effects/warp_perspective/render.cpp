// T3-12 MRD Perspective — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_perspective {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_perspective_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::HomographyWarpRender<mrd::Px8>, mrd::HomographyWarpRender<mrd::Px16>,
                            mrd::HomographyWarpRender<mrd::PxF>);
}

}  // namespace

mrd::HomographyWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_perspective_gen;
    mrd::HomographyWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    float fw, fh;
    aegl::WarpLayerDims(rec, &fw, &fh);
    const double D = rec.v[kParam_ZDistance] / 100.0 * std::sqrt((double)fw * fw + (double)fh * fh);
    const double sc = rec.v[kParam_Scale] / 100.0;
    const double cx = rec.v[kParam_Center], cy = rec.v2[kParam_Center];
    const double t = rec.v[kParam_Tilt] * 0.017453292519943295;
    const double sw = rec.v[kParam_Swing] * 0.017453292519943295;
    const double ro = rec.v[kParam_Roll] * 0.017453292519943295;
    // R = Rz(roll) * Ry(swing) * Rx(tilt), y down / z into the screen.
    const double ct = std::cos(t), st = std::sin(t), cw = std::cos(sw), sww = std::sin(sw);
    const double cr = std::cos(ro), sr = std::sin(ro);
    const double rx[9] = {1, 0, 0, 0, ct, -st, 0, st, ct};
    const double ry[9] = {cw, 0, sww, 0, 1, 0, -sww, 0, cw};
    const double rz[9] = {cr, -sr, 0, sr, cr, 0, 0, 0, 1};
    double t1[9], R[9];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            t1[i * 3 + j] = ry[i * 3] * rx[j] + ry[i * 3 + 1] * rx[3 + j] + ry[i * 3 + 2] * rx[6 + j];
        }
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            R[i * 3 + j] = rz[i * 3] * t1[j] + rz[i * 3 + 1] * t1[3 + j] + rz[i * 3 + 2] * t1[6 + j];
        }
    // Plane point P = R*(s*(sx - fw/2), s*(sy - fh/2), 0) + (0, 0, D); projected
    // X = cx + D*P.x/P.z, Y = cy + D*P.y/P.z. As a homography of (sx, sy, 1):
    const double r1[3] = {R[0] * sc, R[3] * sc, R[6] * sc};
    const double r2[3] = {R[1] * sc, R[4] * sc, R[7] * sc};
    const double tv[3] = {-r1[0] * fw * 0.5 - r2[0] * fh * 0.5, -r1[1] * fw * 0.5 - r2[1] * fh * 0.5,
                          D - r1[2] * fw * 0.5 - r2[2] * fh * 0.5};
    double h[9];
    for (int c = 0; c < 3; ++c) {
        const double col[3] = {c == 0 ? r1[0] : c == 1 ? r2[0] : tv[0],
                               c == 0 ? r1[1] : c == 1 ? r2[1] : tv[1],
                               c == 0 ? r1[2] : c == 1 ? r2[2] : tv[2]};
        h[c] = D * col[0] + cx * col[2];
        h[3 + c] = D * col[1] + cy * col[2];
        h[6 + c] = col[2];
    }
    double inv[9] = {0};
    bool ok = mrd::Invert3x3(h, inv);
    // The inverse's sign is arbitrary; keep w > 0 for points in front.
    if (ok && inv[8] < 0.0) {
        for (int i = 0; i < 9; ++i) inv[i] = -inv[i];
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

}  // namespace fx_warp_perspective
