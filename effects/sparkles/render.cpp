// T9-07 MRD Sparkles — decode + pad + CPU render (gather engine, op 26).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_sparkles {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    // Bright Areas and the Matte read at each sparkle's center (<= Size + 5 core
    // sigma away). Pre-render can't tell whether the Matte is connected, so the
    // pad is always the reach (sparkles by the layer's edge spill past it).
    const float reach = a.p[2] + 5.f * a.p[3] * a.p[15];  // full-res px
    *pad_x = (int)std::ceil(reach * rec.dsx) + 3;
    *pad_y = (int)std::ceil(reach * rec.dsy) + 3;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_sparkles_gen;
    return rec.v[kParam_TwinkleSpeed] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    if (ctx.src2) return aegl::RunSparklesMatteCpu(ctx, Decode(rec), MatteChannel(rec));
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_sparkles_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 26;
    a.p[0] = std::max((float)rec.v[kParam_CellSize], 4.f);
    a.p[1] = (float)(rec.v[kParam_Density] / 100.0);
    a.p[2] = std::min(std::max((float)rec.v[kParam_Size], 1.f), a.p[0]);  // rays stay within the 3x3 cells
    a.p[3] = std::max((float)rec.v[kParam_RayWidth], 0.1f);
    // Core sigma = Ray Width x Core, capped so the 5-sigma reach stays in a cell.
    a.p[15] = std::min(std::max((float)(rec.v[kParam_Core] / 100.0), 0.01f), a.p[0] / (5.f * a.p[3]));
    a.i[0] = (int)rec.v[kParam_Points] == 2 ? 8 : 4;
    a.p[10] = (float)(rec.v[kParam_Rotation] * 0.017453292519943295);
    a.p[4] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.p[5] = (float)(rec.time_sec * rec.v[kParam_TwinkleSpeed]);
    a.p[6] = std::max((float)rec.v[kParam_TwinkleSharpness], 0.1f);
    a.p[13] = (float)(rec.v[kParam_BrightAreas] / 100.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.p[14] = rec.v[kParam_GlowOnly] != 0.0 ? 1.f : 0.f;
    a.p[7] = rec.col[kParam_Tint][0];
    a.p[8] = rec.col[kParam_Tint][1];
    a.p[9] = rec.col[kParam_Tint][2];
    return a;
}

int MatteChannel(const aegl::Recipe& rec) {
    return (int)rec.v[fx_sparkles_gen::kParam_MatteChannel] == 2 ? 2 : 1;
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

}  // namespace fx_sparkles
