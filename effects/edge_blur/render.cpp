// T1-18 MRD Edge Blur — decode + pad + CPU render (relief engine, mode 15, zkind 5).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_edge_blur {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_edge_blur_gen;
    mrd::ReliefArgs a;
    a.mode = mrd::kReliefDepthBlur;
    a.zkind = 5;  // the blur radius from the plane's (the Matte's) edges
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    // Edge Width smooths the plane: a wider band around each edge.
    const float sig = std::max((float)rec.v[kParam_EdgeWidth], 0.f) * 0.5f * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.gx = 0.5f * rec.dsx;  // central difference -> luma per full-res px
    a.gy = 0.5f * rec.dsy;
    a.edge_gain = (float)(rec.v[kParam_EdgeGain] / 100.0);
    a.edge_thr = (float)(rec.v[kParam_EdgeThreshold] / 100.0);
    a.edge_soft = std::max((float)(rec.v[kParam_EdgeSoftness] / 100.0), 1e-3f);
    a.zmax = std::min(std::max((float)rec.v[kParam_BlurWidth], 0.f) * ds, 48.f);  // render px
    a.bd = (int)std::ceil(a.zmax) + 2;
    a.samples = std::min(std::max((int)(rec.v[kParam_Samples] + 0.5), 4), 512);
    a.zshow = rec.v[kParam_ShowEdges] != 0.0 ? 2 : 1;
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

}  // namespace fx_edge_blur
