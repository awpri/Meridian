// Effect-side helpers for the motion-transition engine (mrd/motion.h): card
// transforms -> inverse homographies, the shutter keys for motion blur, the
// exact endpoints, and the CPU run / one-kernel GPU dispatch (MrdMotion).
//
// Both sides are cards in A's layer frame. Any card point can land anywhere,
// so the pad is global (the whole layer is checked out; the Hold-edge taps
// then clamp against the true layer edge). Progress 0 / 100% render as exact
// copies of A / B (comp kMoCopyA / kMoCopyB).
#pragma once

#include <cmath>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "aegl/warp_effect.h"
#include "mrd/motion.h"
#include "mrd_kernel_values.h"

namespace aegl {

// A card move. Render px, layer frame; angles in radians. The card turns
// about its anchor: swivel (about Y), then tilt (about X), then rotation in
// the screen plane; it is scaled / sheared first and translated last (tz
// into the screen). focal > 0: pinhole camera that far in front of the frame
// center (perspective); <= 0: orthographic (2-D moves).
struct MoXform {
    double ax = 0.0, ay = 0.0;
    double tx = 0.0, ty = 0.0, tz = 0.0;
    double rot = 0.0, tilt = 0.0, swivel = 0.0;
    double sx = 1.0, sy = 1.0, shear = 0.0;
    double focal = 0.0;
};

// Inverse map (output layer point -> card layer point), row-major, scaled by a
// positive factor (so w keeps its in-front-of-the-camera sign).
inline void MoInverse(const MoXform& x, double pcx, double pcy, float out[9]) {
    const double cr = std::cos(x.rot), sr = std::sin(x.rot);
    const double ct = std::cos(x.tilt), st = std::sin(x.tilt);
    const double cs = std::cos(x.swivel), ss = std::sin(x.swivel);
    // R = Rz(rot) Rx(tilt) Ry(swivel); only its first two columns are used.
    const double ry[3][2] = {{cs, 0.0}, {0.0, 1.0}, {-ss, 0.0}};
    double rx[3][2];
    for (int j = 0; j < 2; ++j) {
        rx[0][j] = ry[0][j];
        rx[1][j] = ct * ry[1][j] - st * ry[2][j];
        rx[2][j] = st * ry[1][j] + ct * ry[2][j];
    }
    double r[3][2];
    for (int j = 0; j < 2; ++j) {
        r[0][j] = cr * rx[0][j] - sr * rx[1][j];
        r[1][j] = sr * rx[0][j] + cr * rx[1][j];
        r[2][j] = rx[2][j];
    }
    double c0[3], c1[3];
    for (int i = 0; i < 3; ++i) {
        c0[i] = r[i][0] * x.sx;
        c1[i] = r[i][0] * x.shear * x.sy + r[i][1] * x.sy;
    }
    // Forward map in (u - ax, v - ay, 1).
    double h[3][3];
    if (x.focal > 0.0) {
        const double f = x.focal;
        const double X[3] = {c0[0], c1[0], x.ax - pcx + x.tx};
        const double Y[3] = {c0[1], c1[1], x.ay - pcy + x.ty};
        const double W[3] = {c0[2], c1[2], f + x.tz};
        for (int j = 0; j < 3; ++j) {
            h[0][j] = f * X[j] + pcx * W[j];
            h[1][j] = f * Y[j] + pcy * W[j];
            h[2][j] = W[j];
        }
    } else {
        h[0][0] = c0[0]; h[0][1] = c1[0]; h[0][2] = x.ax + x.tx;
        h[1][0] = c0[1]; h[1][1] = c1[1]; h[1][2] = x.ay + x.ty;
        h[2][0] = 0.0;   h[2][1] = 0.0;   h[2][2] = 1.0;
    }
    // Compose with the anchor shift (u, v) -> (u - ax, v - ay).
    for (int i = 0; i < 3; ++i) h[i][2] = h[i][2] - h[i][0] * x.ax - h[i][1] * x.ay;
    const double det = h[0][0] * (h[1][1] * h[2][2] - h[1][2] * h[2][1]) -
                       h[0][1] * (h[1][0] * h[2][2] - h[1][2] * h[2][0]) +
                       h[0][2] * (h[1][0] * h[2][1] - h[1][1] * h[2][0]);
    if (!(std::fabs(det) > 1e-200)) {  // degenerate card: never covers anything
        const float z[9] = {0.f, 0.f, -1.0e6f, 0.f, 0.f, -1.0e6f, 0.f, 0.f, 1.f};
        for (int i = 0; i < 9; ++i) out[i] = z[i];
        return;
    }
    double inv[9];
    inv[0] = (h[1][1] * h[2][2] - h[1][2] * h[2][1]);
    inv[1] = -(h[0][1] * h[2][2] - h[0][2] * h[2][1]);
    inv[2] = (h[0][1] * h[1][2] - h[0][2] * h[1][1]);
    inv[3] = -(h[1][0] * h[2][2] - h[1][2] * h[2][0]);
    inv[4] = (h[0][0] * h[2][2] - h[0][2] * h[2][0]);
    inv[5] = -(h[0][0] * h[1][2] - h[0][2] * h[1][0]);
    inv[6] = (h[1][0] * h[2][1] - h[1][1] * h[2][0]);
    inv[7] = -(h[0][0] * h[2][1] - h[0][1] * h[2][0]);
    inv[8] = (h[0][0] * h[1][1] - h[0][1] * h[1][0]);
    for (double& v : inv) v /= det;
    double s = std::fabs(inv[8]);
    if (!(s > 1e-12)) {
        s = 0.0;
        for (double v : inv) s = std::fabs(v) > s ? std::fabs(v) : s;
    }
    for (int i = 0; i < 9; ++i) out[i] = (float)(inv[i] / s);
}

// Motion-blur shutter half-width (progress units): Blur (fraction of the
// transition) centered on u, narrowed at the ends so it vanishes there.
inline double MoShutterHalf(double u, double blur) {
    double h = 0.5 * (blur > 0.0 ? blur : 0.0);
    if (h > u) h = u;
    if (h > 1.0 - u) h = 1.0 - u;
    return h > 0.0 ? h : 0.0;
}

// Keys for one side: xf(u_k) at u_k = u + h (2k / (K - 1) - 1).
template <class XfAt>
void MoFillKeys(mrd::MotionArgs& a, int side, double u, double h, double pcx, double pcy, XfAt xf) {
    for (int k = 0; k < mrd::kMotionKeys; ++k) {
        const double uk = u + h * (2.0 * k / (mrd::kMotionKeys - 1) - 1.0);
        MoInverse(xf(uk), pcx, pcy, a.key[side][k]);
    }
}

inline void MoIdentityKeys(mrd::MotionArgs& a, int side) {
    for (int k = 0; k < mrd::kMotionKeys; ++k)
        for (int i = 0; i < 9; ++i) a.key[side][k][i] = (i == 0 || i == 4 || i == 8) ? 1.f : 0.f;
}

// Layer frame: card rect size and the layer coords of dst(0,0).
inline void MoFrame(mrd::MotionArgs& a, const Recipe& rec) {
    WarpLayerDims(rec, &a.lw, &a.lh);
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
}

// Exact endpoints: progress 0 / 1 render as copies of A / B.
inline void MoEnds(mrd::MotionArgs& a, double u) {
    if (u <= 0.0) a.comp = mrd::kMoCopyA;
    if (u >= 1.0) a.comp = mrd::kMoCopyB;
}

// Transition easing: mrd::MotionEase ids 1..4, plus 5 = whip (smooth of smooth).
inline double MoEaseCurve(int id, double u) {
    if (id == 5) return (double)mrd::MotionEase(2, mrd::MotionEase(2, (float)u));
    return (double)mrd::MotionEase(id, (float)u);
}

inline PF_Err RunMotionCpu(const CpuCtx& ctx, mrd::MotionArgs a) {
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = ctx.origin2_x;
    a.origin2_y = ctx.origin2_y;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::MotionRender(SrcView<mrd::Px8>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px8>(ctx.src2) : mrd::ConstView<mrd::Px8>{},
                              DstView<mrd::Px8>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::MotionRender(SrcView<mrd::Px16>(ctx.src),
                              ctx.src2 ? SrcView<mrd::Px16>(ctx.src2) : mrd::ConstView<mrd::Px16>{},
                              DstView<mrd::Px16>(ctx.dst), a);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::MotionRender(SrcView<mrd::PxF>(ctx.src),
                              ctx.src2 ? SrcView<mrd::PxF>(ctx.src2) : mrd::ConstView<mrd::PxF>{},
                              DstView<mrd::PxF>(ctx.dst), a);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

inline PF_Err RunMotionGpu(const GpuCtx& ctx, const mrd::MotionArgs& a) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;  // placeholder when disconnected
    mrd::MrdMotionValues v;
    v.aPitch = (int)(ctx.src->rowbytes / kBpp);
    v.bPitch = (int)(b->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.aW = ctx.src->width;
    v.aH = ctx.src->height;
    v.bW = b->width;
    v.bH = b->height;
    v.offAX = ctx.origin_x;
    v.offAY = ctx.origin_y;
    v.offBX = ctx.origin2_x;
    v.offBY = ctx.origin2_y;
    v.hasB = ctx.src2 ? 1 : 0;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.lw = a.lw;
    v.lh = a.lh;
    v.mode = a.mode;
    v.comp = a.comp;
    v.samples = a.samples;
    v.statics = a.statics;
    v.ease = a.ease;
    v.i0 = a.i[0];
    v.i1 = a.i[1];
    v.salt = (int)a.salt;
    v.mix = a.mix;
    v.splitX = a.split_x;
    v.splitY = a.split_y;
    for (int k = 0; k < mrd::kMotionKeys; ++k)
        for (int i = 0; i < 9; ++i) {
            v.ka[k * 9 + i] = a.key[0][k][i];
            v.kb[k * 9 + i] = a.key[1][k][i];
        }
    for (int i = 0; i < 16; ++i) v.p[i] = a.p[i];
    GpuDispatch d[1];
    d[0] = {"MrdMotion", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, b, ctx.dst, nullptr}, 3,
            &v, sizeof(v)};
    return GpuRun(ctx, d, 1);
}

}  // namespace aegl
