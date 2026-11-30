// T7-07 MRD Shake — pad + CPU render (warp engine).
#include "render.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_shake {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_shake_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::TransformWarpRender<mrd::Px8>, mrd::TransformWarpRender<mrd::Px16>,
                            mrd::TransformWarpRender<mrd::PxF>);
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_shake_gen;
    return rec.v[kParam_Frequency] != 0.0;
}

}  // namespace

mrd::TransformWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_shake_gen;
    mrd::TransformWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    const int oct = (int)std::lround(std::min(std::max(rec.v[kParam_Detail], 1.0), 4.0));
    // Smooth 1-D value noise of time (smoothstep between hashed knots), octaves.
    auto noise1 = [&](double t, uint32_t salt) {
        const double i = std::floor(t), f = t - i, u = f * f * (3.0 - 2.0 * f);
        const double a0 = 2.0 * mrd::Hash01((uint32_t)(int64_t)i, seed, salt) - 1.0;
        const double a1 = 2.0 * mrd::Hash01((uint32_t)(int64_t)(i + 1.0), seed, salt) - 1.0;
        return a0 + (a1 - a0) * u;
    };
    auto fbm = [&](double t, uint32_t salt) {
        double s = 0.0, amp = 1.0, norm = 0.0, fq = 1.0;
        for (int o = 0; o < oct; ++o) {
            s += amp * noise1(t * fq + 17.0 * o, salt + (uint32_t)o * 0x9E3779B9u);
            norm += amp;
            amp *= 0.5;
            fq *= 2.0;
        }
        return s / norm;
    };
    const double t = rec.time_sec * std::max(rec.v[kParam_Frequency], 0.0);
    const double dx = fbm(t, 0x68E31DA4u) * rec.v[kParam_AmplitudeX];
    const double dy = fbm(t, 0x2C1B3C6Du) * rec.v[kParam_AmplitudeY];
    const double th = fbm(t, 0x297A2D39u) * rec.v[kParam_Rotation] * 0.017453292519943295;
    double s = 1.0 + (0.5 + 0.5 * fbm(t, 0x5851F42Du)) * rec.v[kParam_Zoom] / 100.0;
    if (rec.v[kParam_HideEdges] != 0.0) {
        // Cover the largest possible move: 2x the offsets over the frame plus the
        // corner swing of the largest rotation.
        const double fw = std::max((double)rec.ref_width, 1.0), fh = std::max((double)rec.ref_height, 1.0);
        const double rmax = rec.v[kParam_Rotation] * 0.017453292519943295;
        s *= 1.0 + 2.0 * std::max(rec.v[kParam_AmplitudeX] / fw, rec.v[kParam_AmplitudeY] / fh) +
             std::sin(std::min(rmax, 1.5)) * (fw + fh) / std::min(fw, fh) * 0.5;
    }
    a.ax = lw * 0.5f;
    a.ay = lh * 0.5f;
    a.px = a.ax + (float)(dx * rec.dsx);
    a.py = a.ay + (float)(dy * rec.dsy);
    const double cs = std::cos(th), sn = std::sin(th);
    a.m00 = (float)(cs / s);
    a.m01 = (float)(sn / s);
    a.m10 = (float)(-sn / s);
    a.m11 = (float)(cs / s);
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_shake
