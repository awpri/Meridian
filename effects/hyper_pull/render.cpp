// T8-80 MRD Zoom Pull — decode + CPU render (generic dissolve-through-X on
// the zoom-burst gather op 2: aegl/through_effect.h runs it on each side, then
// the exact-endpoint mix). One zoom path runs across the whole transition: the
// outgoing side zooms out 1 -> 2^-Zoom Range, the incoming side 2^Zoom Range -> 1.
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "aegl/through_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_hyper_pull {
namespace {

constexpr double kDir = -1.0;  // -1 pull (away from the camera); MRD Zoom Push is +1

// A zoom samples far from the pixel it fills, so every render sees the whole
// layer (ROI-independent); with Hold edges and the result clipped to the layer,
// the output never grows.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

bool Clip(const aegl::Recipe&) { return true; }

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_hyper_pull_gen;
    return rec.v[kParam_Shake] != 0.0 && rec.v[kParam_ShakeRate] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    int call = 0;  // RunThroughCpu runs the outgoing side first, then the incoming one
    return aegl::RunThroughCpu(ctx, Mix(rec), Envelope(rec) > 0.f, [&](const aegl::CpuCtx& sub) -> PF_Err {
        return aegl::RunGatherCpu(sub, Decode(rec, call++ == 0 ? 0 : 1));
    });
}

}  // namespace

float Mix(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_hyper_pull_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float Envelope(const aegl::Recipe& rec) { return mrd::ThroughEnvelope(Mix(rec)); }

mrd::GatherArgs Decode(const aegl::Recipe& rec, int side) {
    using namespace fx_hyper_pull_gen;
    const float p = Mix(rec);
    const double q = side == 0 ? (double)p : (double)p - 1.0;  // 0 -> 1 outgoing, -1 -> 0 incoming
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, true);
    a.op = 2;
    const double burst = std::min(std::max(rec.v[kParam_Burst] / 100.0, 0.0), 1.0);
    const double lz = kDir * rec.v[kParam_ZoomRange] * 0.6931471805599453 * q;
    a.p[2] = (float)std::exp(lz * (1.0 - burst));
    a.p[3] = (float)std::exp(lz);
    const double rot = -rec.v[kParam_Spin] * 0.017453292519943295 * q;
    a.p[4] = (float)(rot * (1.0 - burst));
    a.p[5] = (float)rot;
    // One jolt per 1 / rate seconds, hashed (repeatable) from the step index;
    // it rides the same strength on both sides, peaking mid-transition.
    const double e = Envelope(rec);
    const double rate = std::max(rec.v[kParam_ShakeRate], 0.0);
    const uint32_t step = (uint32_t)(int32_t)std::floor(rec.time_sec * rate);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    auto rnd = [&](uint32_t salt) { return 2.0 * mrd::Hash01(step, seed, salt) - 1.0; };
    const double sh = rec.v[kParam_Shake] * e * aegl::GatherScale(rec);
    a.p[0] = (float)(rec.v[kParam_Center] + rnd(0x68E31DA4u) * sh);
    a.p[1] = (float)(rec.v2[kParam_Center] + rnd(0x2C1B3C6Du) * sh);
    a.i[0] = std::max(1, (int)(rec.v[kParam_Samples] + 0.5));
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
        Clip,         // the zoom must not grow the result; held edges fill what it uncovers
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_hyper_pull
