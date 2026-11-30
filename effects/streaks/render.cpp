// T9-06 MRD Streaks — decode + pad + CPU render (gather engine, op 25).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_streaks {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    const float dx = std::max(std::fabs(a.p[0]), std::fabs(lw - a.p[0]));
    const float dy = std::max(std::fabs(a.p[1]), std::fabs(lh - a.p[1]));
    const float dq = std::sqrt(dx * dx + dy * dy);
    const float sh = std::max(std::sqrt(a.p[6] * a.p[6] + a.p[7] * a.p[7]),
                              std::sqrt(a.p[8] * a.p[8] + a.p[9] * a.p[9]));
    const float reach = sh + (std::max(a.p[2], a.p[3]) + 1.f) * dq;
    const int pad = (int)std::ceil(std::min(reach, 60000.f)) + 2;
    *pad_x = pad;
    *pad_y = pad;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_streaks_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_streaks_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 25;
    a.p[0] = (float)rec.v[kParam_Center];
    a.p[1] = (float)rec.v2[kParam_Center];
    a.p[2] = (float)std::max(0.01, rec.v[kParam_FromScale] / 100.0);
    a.p[3] = (float)std::max(0.01, rec.v[kParam_ToScale] / 100.0);
    a.p[4] = (float)(rec.v[kParam_FromRotation] * 0.017453292519943295);
    a.p[5] = (float)(rec.v[kParam_ToRotation] * 0.017453292519943295);
    a.p[6] = (float)(rec.v[kParam_FromOffsetX] * rec.dsx);
    a.p[7] = (float)(rec.v[kParam_FromOffsetY] * rec.dsy);
    a.p[8] = (float)(rec.v[kParam_ToOffsetX] * rec.dsx);
    a.p[9] = (float)(rec.v[kParam_ToOffsetY] * rec.dsy);
    a.i[0] = std::max(1, (int)(rec.v[kParam_Samples] + 0.5));
    a.p[10] = (float)(rec.v[kParam_Threshold] / 100.0);
    a.p[11] = (float)(rec.v[kParam_Knee] / 100.0);
    a.p[12] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.p[13] = rec.col[kParam_Tint][0];
    a.p[14] = rec.col[kParam_Tint][1];
    a.p[15] = rec.col[kParam_Tint][2];
    a.p[16] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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
        Clip,  // Repeat Edge Pixels keeps the result on the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_streaks
