// T4-14 MRD Halftone Color — decode + pad + CPU render (relief engine, mode 6).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_halftone_color {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_halftone_color_gen;
    mrd::ReliefArgs a;
    a.mode = 6;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_SmoothSource], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.cell = std::max((float)rec.v[kParam_DotSize] * ds, 1.f);
    const int dots = (int)rec.v[kParam_Dots];
    a.screens = dots == 3 ? -3 : (dots == 2 ? 4 : 3);
    const double base = rec.v[kParam_Angle];
    const double offs[4] = {15.0, 75.0, 0.0, 45.0};
    for (int k = 0; k < 4; ++k) {
        const double th = (base + offs[k]) * 0.017453292519943295;
        a.cs[k] = (float)std::cos(th);
        a.sn[k] = (float)std::sin(th);
    }
    a.bd = aegl::ReliefBorder(a.mode, a.cell);
    for (int c = 0; c < 3; ++c) {
        a.ink[c] = 0.f;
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

}  // namespace fx_halftone_color
