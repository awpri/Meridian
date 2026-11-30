// T3-26 MRD Edge Stretch — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_edge_stretch {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_edge_stretch_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::EdgeStretchRender<mrd::Px8>, mrd::EdgeStretchRender<mrd::Px16>,
                            mrd::EdgeStretchRender<mrd::PxF>);
}

}  // namespace

mrd::EdgeStretchArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_edge_stretch_gen;
    mrd::EdgeStretchArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    float fw, fh;
    aegl::WarpLayerDims(rec, &fw, &fh);
    a.vertical = (int)rec.v[kParam_Direction] == 2 ? 1 : 0;
    a.extent = a.vertical ? fh : fw;
    double cw = rec.v[kParam_CenterWidth] / 100.0;
    cw = cw < 0.01 ? 0.01 : (cw > 0.98 ? 0.98 : cw);
    double sq = rec.v[kParam_Squeeze] / 100.0;
    sq = sq < 0.1 ? 0.1 : (sq > 1.0 ? 1.0 : sq);
    a.half_out = (float)(cw * 0.5);
    double hs = cw * 0.5 / sq;
    a.half_src = (float)(hs > 0.499 ? 0.499 : hs);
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
        aegl::WarpClip,  // warps never grow the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_warp_edge_stretch
