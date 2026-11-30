// T4-15 MRD Halftone Rings — decode + pad + CPU render (relief engine, mode 7).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_halftone_rings {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_halftone_rings_gen;
    mrd::ReliefArgs a;
    a.mode = 7;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_SmoothSource], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.cell = std::max((float)rec.v[kParam_RingSpacing] * ds, 1.f);
    a.ring_x = (float)rec.v[kParam_Center];
    a.ring_y = (float)rec.v2[kParam_Center];
    a.bd = aegl::ReliefBorder(a.mode, a.cell);
    for (int c = 0; c < 3; ++c) {
        a.ink[c] = rec.col[kParam_DarkColor][c];
        a.paper[c] = rec.col[kParam_LightColor][c];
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

}  // namespace fx_halftone_rings
