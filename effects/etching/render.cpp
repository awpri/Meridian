// T4-07 MRD Etching — decode + pad + CPU render (relief engine, mode 8).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_etching {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_etching_gen;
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
    a.cell = std::max((float)(100.0 / std::max(rec.v[kParam_LinesFrequency], 0.01)) * ds, 1.f);
    a.screens = 2;
    a.lw = std::min(std::max((float)(rec.v[kParam_LineWeight] / 100.0), 0.f), 1.f);
    {
        const double th = (rec.v[kParam_Angle] + 0.0) * 0.017453292519943295;
        a.cs[0] = (float)std::cos(th);
        a.sn[0] = (float)std::sin(th);
        a.lo[0] = 0.f;
        a.hi[0] = 1.f;
    }
    {
        const double th = (rec.v[kParam_Angle] + rec.v[kParam_CrossAngle]) * 0.017453292519943295;
        a.cs[1] = (float)std::cos(th);
        a.sn[1] = (float)std::sin(th);
        a.lo[1] = 0.5f;
        a.hi[1] = 1.f;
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

}  // namespace fx_etching
