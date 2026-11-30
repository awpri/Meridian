// T2-27 MRD Muzzle Flash — decode + pad + CPU render (gather engine, op 18).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_muzzle_flash {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe&) { return true; }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_muzzle_flash_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 18;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.salt = seed + (uint32_t)fkey * 7919u;
    a.i[1] = mrd::Hash01((uint32_t)fkey, seed, 0x3C6EF372u) < rec.v[kParam_Probability] / 100.0 ? 1 : 0;
    a.p[0] = (float)rec.v[kParam_Position];
    a.p[1] = (float)rec.v2[kParam_Position];
    a.p[2] = std::max((float)rec.v[kParam_Size] * aegl::GatherScale(rec), 0.5f);
    a.p[3] = (float)(rec.v[kParam_Direction] * 0.017453292519943295);
    a.p[4] = (float)(rec.v[kParam_ForwardStretch] / 100.0);
    a.i[0] = (int)(rec.v[kParam_Rays] + 0.5);
    a.p[6] = (float)(rec.v[kParam_RayRandomness] / 100.0);
    a.p[7] = std::max((float)(rec.v[kParam_RayWidth] * 0.017453292519943295), 1e-3f);
    a.p[8] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.p[9] = (float)(rec.v[kParam_CoreSize] / 100.0);
    a.p[10] = rec.col[kParam_InnerColor][0];
    a.p[11] = rec.col[kParam_InnerColor][1];
    a.p[12] = rec.col[kParam_InnerColor][2];
    a.p[13] = rec.col[kParam_MidColor][0];
    a.p[14] = rec.col[kParam_MidColor][1];
    a.p[15] = rec.col[kParam_MidColor][2];
    a.p[16] = rec.col[kParam_OuterColor][0];
    a.p[17] = rec.col[kParam_OuterColor][1];
    a.p[18] = rec.col[kParam_OuterColor][2];
    a.p[19] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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
        nullptr,  // light spreads past the layer
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_muzzle_flash
