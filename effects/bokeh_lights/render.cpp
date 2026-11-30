// T2-23 MRD Bokeh Lights — decode + pad + CPU render (gather engine, op 19).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_bokeh_lights {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 0;
    *pad_y = 0;
}


bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_bokeh_lights_gen;
    return rec.v[kParam_Twinkle] != 0.0 || rec.v[kParam_DriftSpeed] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_bokeh_lights_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 19;
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;  // render px
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    (void)lw;
    (void)lh;
    a.p[0] = std::max((float)rec.v[kParam_CellSize], 4.f);
    a.p[1] = (float)(rec.v[kParam_Density] / 100.0);
    a.p[2] = std::max((float)rec.v[kParam_Size], 0.5f);
    a.p[3] = std::min(std::max((float)(rec.v[kParam_SizeVariation] / 100.0), 0.f), 1.f);
    a.i[0] = (int)(rec.v[kParam_IrisBlades] + 0.5);
    a.p[4] = (float)(rec.v[kParam_IrisRotation] * 0.017453292519943295);
    a.p[5] = std::min(std::max((float)(rec.v[kParam_EdgeSoftness] / 100.0), 0.f), 1.f);
    a.p[6] = (float)(rec.v[kParam_Rim] / 100.0);
    a.p[7] = rec.col[kParam_ColorA][0];
    a.p[8] = rec.col[kParam_ColorA][1];
    a.p[9] = rec.col[kParam_ColorA][2];
    a.p[10] = rec.col[kParam_ColorB][0];
    a.p[11] = rec.col[kParam_ColorB][1];
    a.p[12] = rec.col[kParam_ColorB][2];
    a.p[13] = (float)(rec.v[kParam_ColorJitter] / 100.0);
    a.p[14] = (float)(rec.v[kParam_Intensity] / 100.0);
    a.p[15] = std::min(std::max((float)(rec.v[kParam_Twinkle] / 100.0), 0.f), 1.f);
    a.p[16] = (float)(rec.time_sec * rec.v[kParam_TwinkleSpeed]);
    {
        const double da = rec.v[kParam_DriftAngle] * 0.017453292519943295;
        const double dd = rec.v[kParam_DriftSpeed] * rec.time_sec;
        a.p[17] = (float)(std::cos(da) * dd);
        a.p[18] = (float)(std::sin(da) * dd);
    }
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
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

}  // namespace fx_bokeh_lights
