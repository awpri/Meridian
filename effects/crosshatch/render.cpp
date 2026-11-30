// T4-08 MRD Crosshatch — decode + pad + CPU render (relief engine, mode 8).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_crosshatch {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_crosshatch_gen;
    mrd::ReliefArgs a;
    a.mode = 8;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_SmoothSource], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.gx = 0.5f * rec.dsx;  // central difference -> luma per full-res px
    a.gy = 0.5f * rec.dsy;
    a.cell = std::max((float)rec.v[kParam_LineSpacing] * ds, 1.f);
    a.screens = 4;
    a.lw = std::min(std::max((float)(rec.v[kParam_StrokeWidth] / 100.0), 0.f), 1.f);
    a.stroke_len = std::max((float)rec.v[kParam_StrokeLength], 0.f) * ds;
    a.jitter = (float)(rec.v[kParam_StrokeJitter] / 100.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    {
        const double th = (rec.v[kParam_Angle] + 45.0) * 0.017453292519943295;
        a.cs[0] = (float)std::cos(th);
        a.sn[0] = (float)std::sin(th);
        a.lo[0] = 0.15f;
        a.hi[0] = 0.25f;
    }
    {
        const double th = (rec.v[kParam_Angle] + -45.0) * 0.017453292519943295;
        a.cs[1] = (float)std::cos(th);
        a.sn[1] = (float)std::sin(th);
        a.lo[1] = 0.35f;
        a.hi[1] = 0.45f;
    }
    {
        const double th = (rec.v[kParam_Angle] + 0.0) * 0.017453292519943295;
        a.cs[2] = (float)std::cos(th);
        a.sn[2] = (float)std::sin(th);
        a.lo[2] = 0.55f;
        a.hi[2] = 0.65f;
    }
    {
        const double th = (rec.v[kParam_Angle] + 90.0) * 0.017453292519943295;
        a.cs[3] = (float)std::cos(th);
        a.sn[3] = (float)std::sin(th);
        a.lo[3] = 0.75f;
        a.hi[3] = 0.85f;
    }
    for (int c = 0; c < 3; ++c) {
        a.ink[c] = rec.col[kParam_InkColor][c];
        a.paper[c] = rec.col[kParam_PaperColor][c];
    }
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
        aegl::ReliefClip,  // the relief never grows the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_crosshatch
