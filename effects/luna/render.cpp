// T2-32 MRD Moon — decode + pad + CPU render (gather engine, op 44).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_luna {
namespace {

// A generator over the layer: each pixel reads only its own source pixel.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    (void)rec;
    *pad_x = 0;
    *pad_y = 0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_luna_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 44;
    a.i[0] = rec.v[kParam_MoonOnly] != 0.0 ? 1 : 0;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float rf = std::max((float)rec.v[kParam_Radius], 1.f);  // full-res px
    a.p[0] = (float)rec.v[kParam_Center];
    a.p[1] = (float)rec.v2[kParam_Center];
    a.p[2] = std::max(rf * ds, 0.5f);
    a.p[25] = rf;  // surface features in full-res px: the same face at any resolution
    // Sun direction (x right, y down, z toward the viewer): its angle from the
    // viewer is 0 at full (Phase 50%) and 180 degrees at new (0% / 100%);
    // waxing moons are lit from the right.
    const double ph = std::min(std::max(rec.v[kParam_Phase] / 100.0, 0.0), 1.0);
    const double al = 3.14159265358979323846 * std::fabs(2.0 * ph - 1.0);
    const double side = ph < 0.5 ? 1.0 : -1.0;
    const double th = rec.v[kParam_TerminatorAngle] * 0.017453292519943295;
    const double sx = side * std::sin(al);
    a.p[3] = (float)(sx * std::cos(th));
    a.p[4] = (float)(sx * std::sin(th));
    a.p[5] = (float)std::cos(al);
    for (int c = 0; c < 3; ++c) {
        a.p[6 + c] = rec.col[kParam_MoonColor][c];
        a.p[15 + c] = rec.col[kParam_GlowColor][c];
        a.p[19 + c] = rec.col[kParam_HazeColor][c];
    }
    a.p[9] = (float)(rec.v[kParam_Maria] / 100.0);
    a.p[10] = (float)(rec.v[kParam_Craters] / 100.0);
    a.p[11] = (float)(rec.v[kParam_Detail] / 100.0);
    a.p[12] = (float)(rec.v[kParam_Earthshine] / 100.0);
    a.p[13] = (float)(rec.v[kParam_Glow] / 100.0);
    a.p[14] = std::max((float)rec.v[kParam_GlowSize] * ds, 0.5f);
    a.p[18] = (float)(rec.v[kParam_Haze] / 100.0);
    const double rot = rec.v[kParam_Rotation] * 0.017453292519943295;
    a.p[22] = (float)std::cos(rot);
    a.p[23] = (float)std::sin(rot);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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
        nullptr,  // clip_output_to_input
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_luna
