// T9-02 MRD Directional Edges — decode + pad + CPU render (relief engine, mode 12).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_edges_directional {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_edges_directional_gen;
    mrd::ReliefArgs a;
    a.mode = 12;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_EdgeSmooth], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.gx = 0.5f * rec.dsx;  // central difference -> luma per full-res px
    a.gy = 0.5f * rec.dsy;
    a.bd = aegl::ReliefBorder(a.mode, 0.f);
    a.edge_gain = (float)(rec.v[kParam_EdgeGain] / 100.0);
    a.edge_add = (int)rec.v[kParam_Composite] == 2 ? 1 : 0;
    a.edge_kind = 2;
    const double th = rec.v[kParam_Direction] * 0.017453292519943295;
    a.cs[0] = (float)std::cos(th);
    a.sn[0] = (float)std::sin(th);
    a.edge_pow = std::max((float)rec.v[kParam_Selectivity], 1.f);
    for (int c = 0; c < 3; ++c) a.ink[c] = rec.col[kParam_EdgeColor][c];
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

}  // namespace fx_edges_directional
