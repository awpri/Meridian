// T3-07 MRD Chroma Warp — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_chroma {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_chroma_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::ChromaWarpRender<mrd::Px8>, mrd::ChromaWarpRender<mrd::Px16>,
                            mrd::ChromaWarpRender<mrd::PxF>);
}

}  // namespace

mrd::ChromaWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_chroma_gen;
    mrd::ChromaWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], false);
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];
    a.bands = (int)std::floor(rec.v[kParam_Bands] + 0.5);
    a.bands = a.bands < 3 ? 3 : (a.bands > 12 ? 12 : a.bands);
    a.s0 = (float)(rec.v[kParam_FromScale] / 100.0);
    a.s1 = (float)(rec.v[kParam_ToScale] / 100.0);
    a.r0 = aegl::WarpRad(rec.v[kParam_FromRotation]);
    a.r1 = aegl::WarpRad(rec.v[kParam_ToRotation]);
    mrd::ChromaWarpNorms(a.bands, &a.norm_r, &a.norm_g, &a.norm_b);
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

}  // namespace fx_warp_chroma
