// T4-06 MRD Sketch — decode + pad + CPU render (relief engine, mode 8).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_sketch {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_sketch_gen;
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
    a.screens = 2;
    a.lw = 0.45f * std::min(std::max((float)(rec.v[kParam_Hatching] / 100.0), 0.f), 1.f);
    a.stroke_len = std::max((float)rec.v[kParam_StrokeLength], 0.f) * ds;
    a.jitter = (float)(rec.v[kParam_StrokeJitter] / 100.0);
    a.salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.edge_gain = std::max((float)rec.v[kParam_OutlineStrength], 0.f);
    a.edge_thr = (float)(rec.v[kParam_OutlineThreshold] / 100.0);
    a.edge_soft = 0.4f;
    {
        const double th = (rec.v[kParam_HatchAngle] + 0.0) * 0.017453292519943295;
        a.cs[0] = (float)std::cos(th);
        a.sn[0] = (float)std::sin(th);
        a.lo[0] = 0.25f;
        a.hi[0] = 0.75f;
    }
    {
        const double th = (rec.v[kParam_HatchAngle] + 80.0) * 0.017453292519943295;
        a.cs[1] = (float)std::cos(th);
        a.sn[1] = (float)std::sin(th);
        a.lo[1] = 0.55f;
        a.hi[1] = 1.f;
    }
    for (int c = 0; c < 3; ++c) {
        a.ink[c] = rec.col[kParam_PencilColor][c];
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

}  // namespace fx_sketch
