// T8-50 MRD Through Shake — decode + pad + CPU render (generic dissolve-through-X:
// aegl/through_effect.h runs the engine on both sides at the envelope strength,
// then the exact-endpoint mix).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/through_effect.h"
#include "effect_gen.h"
#include "aegl/warp_effect.h"
#include "mrd/noise.h"

namespace fx_through_shake {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_through_shake_gen;
    const mrd::TransformWarpArgs a = Decode(rec);
    (void)a;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::TransformWarpArgs a = Decode(rec);
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f,
                               [&](const aegl::CpuCtx& sub) -> PF_Err {
                                   return aegl::RunWarpCpu(sub, a, mrd::TransformWarpRender<mrd::Px8>,
                                                           mrd::TransformWarpRender<mrd::Px16>,
                                                           mrd::TransformWarpRender<mrd::PxF>);
                               });
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_through_shake_gen;
    return rec.v[kParam_ShakeRate] != 0.0;
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_through_shake_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::TransformWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_through_shake_gen;
    const float mix = Mix(rec);
    const float e = mrd::ThroughEnvelope(mix);
    (void)mix;
    mrd::TransformWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    // One jolt per 1/rate seconds, hashed (repeatable) from the step index.
    const double rate = std::max(rec.v[kParam_ShakeRate], 0.0);
    const uint32_t step = (uint32_t)(int32_t)std::floor(rec.time_sec * rate);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    auto rnd = [&](uint32_t salt) { return 2.0 * mrd::Hash01(step, seed, salt) - 1.0; };
    const double dx = rnd(0x68E31DA4u) * rec.v[kParam_PeakShake] * e;
    const double dy = rnd(0x2C1B3C6Du) * rec.v[kParam_PeakShake] * e;
    const double th = rnd(0x297A2D39u) * rec.v[kParam_PeakRotation] * e * 0.017453292519943295;
    const double s = 1.0 + (0.5 + 0.5 * rnd(0x5851F42Du)) * rec.v[kParam_PeakZoom] / 100.0 * e;
    a.ax = lw * 0.5f;
    a.ay = lh * 0.5f;
    a.px = a.ax + (float)(dx * rec.dsx);
    a.py = a.ay + (float)(dy * rec.dsy);
    const double cs = std::cos(th), sn = std::sin(th);
    // Inverse of F = s R (y-down: positive rotation is clockwise on screen).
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
        nullptr,  // clipping would drop the B side
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_through_shake
