// T2-20 MRD Hotspot Glows — decode + pad + CPU render (gather engine, op 17).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_hotspot_glows {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_hotspot_glows_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 17;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    a.p[0] = (float)rec.v[kParam_Spot1Position];
    a.p[1] = (float)rec.v2[kParam_Spot1Position];
    a.p[2] = (float)rec.v[kParam_Spot1Size] * aegl::GatherScale(rec);
    a.p[3] = (float)(rec.v[kParam_Spot1Intensity] / 100.0);
    a.p[4] = rec.col[kParam_Spot1Color][0];
    a.p[5] = rec.col[kParam_Spot1Color][1];
    a.p[6] = rec.col[kParam_Spot1Color][2];
    a.p[7] = (float)rec.v[kParam_Spot2Position];
    a.p[8] = (float)rec.v2[kParam_Spot2Position];
    a.p[9] = (float)rec.v[kParam_Spot2Size] * aegl::GatherScale(rec);
    a.p[10] = (float)(rec.v[kParam_Spot2Intensity] / 100.0);
    a.p[11] = rec.col[kParam_Spot2Color][0];
    a.p[12] = rec.col[kParam_Spot2Color][1];
    a.p[13] = rec.col[kParam_Spot2Color][2];
    a.p[14] = (float)rec.v[kParam_Spot3Position];
    a.p[15] = (float)rec.v2[kParam_Spot3Position];
    a.p[16] = (float)rec.v[kParam_Spot3Size] * aegl::GatherScale(rec);
    a.p[17] = (float)(rec.v[kParam_Spot3Intensity] / 100.0);
    a.p[18] = rec.col[kParam_Spot3Color][0];
    a.p[19] = rec.col[kParam_Spot3Color][1];
    a.p[20] = rec.col[kParam_Spot3Color][2];
    a.p[21] = (float)rec.v[kParam_Spot4Position];
    a.p[22] = (float)rec.v2[kParam_Spot4Position];
    a.p[23] = (float)rec.v[kParam_Spot4Size] * aegl::GatherScale(rec);
    a.p[24] = (float)(rec.v[kParam_Spot4Intensity] / 100.0);
    a.p[25] = rec.col[kParam_Spot4Color][0];
    a.p[26] = rec.col[kParam_Spot4Color][1];
    a.p[27] = rec.col[kParam_Spot4Color][2];
    a.i[0] = std::min(std::max((int)(rec.v[kParam_Spots] + 0.5), 1), 4);
    a.p[28] = (float)(rec.v[kParam_Core] / 100.0);
    a.p[29] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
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
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_hotspot_glows
