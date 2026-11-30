// T1-17 MRD Grain Removal — decode + pad + CPU render (relief engine, mode 16).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_grain_removal {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_grain_removal_gen;
    mrd::ReliefArgs a;
    a.mode = 16;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_Smoothness], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.range = std::max((float)(rec.v[kParam_DetailTolerance] / 100.0), 1e-3f);
    a.gx = 0.5f * rec.dsx;
    a.gy = 0.5f * rec.dsy;
    a.amt_l = (float)(rec.v[kParam_LumaAmount] / 100.0);
    a.amt_c = (float)(rec.v[kParam_ChromaAmount] / 100.0);
    a.edge_gain = std::max((float)rec.v[kParam_EdgesScale], 0.f);
    a.edge_thr = (float)(rec.v[kParam_EdgesThreshold] / 100.0);
    a.edge_soft = 0.4f;
    a.show_matte = (int)rec.v[kParam_Show] == 2 ? 1 : 0;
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

}  // namespace fx_grain_removal
