// T3-15 MRD Puff — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_puff {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_puff_gen;
    // |disp| <= |amount|/2 (clamped gradient) + the gradient taps' reach.
    const double amt = std::fabs(rec.v[kParam_Amount]) * 0.5 + rec.v[kParam_Smoothness];
    aegl::WarpBoundedPad(rec, (float)(amt * rec.dsx), (float)(amt * rec.dsy), rec.v[kParam_Edges],
                         pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::PuffWarpRender<mrd::Px8>, mrd::PuffWarpRender<mrd::Px16>,
                            mrd::PuffWarpRender<mrd::PxF>);
}

}  // namespace

mrd::PuffWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_puff_gen;
    mrd::PuffWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    const double amt = rec.v[kParam_Amount];
    a.amount_x = (float)(amt * rec.dsx);
    a.amount_y = (float)(amt * rec.dsy);
    const double d = rec.v[kParam_Smoothness] < 1.0 ? 1.0 : rec.v[kParam_Smoothness];
    a.dist = (float)(d * 0.5 * (rec.dsx + rec.dsy));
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

}  // namespace fx_warp_puff
