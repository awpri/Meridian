// T3-28 MRD Warped Mirror — pad + CPU render (warp engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_mirror {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_mirror_gen;
    aegl::WarpGlobalPad(rec, pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::MirrorWarpRender<mrd::Px8>, mrd::MirrorWarpRender<mrd::Px16>,
                            mrd::MirrorWarpRender<mrd::PxF>);
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_warp_mirror_gen;
    return rec.v[kParam_RippleSpeed] != 0.0;
}

}  // namespace

mrd::MirrorWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_mirror_gen;
    mrd::MirrorWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.px = (float)rec.v[kParam_AxisPoint];
    a.py = (float)rec.v2[kParam_AxisPoint];
    const double th = rec.v[kParam_AxisAngle] * 0.017453292519943295;
    a.cs = (float)std::cos(th);
    a.sn = (float)std::sin(th);
    a.side = (int)rec.v[kParam_MirrorSide] == 2 ? -1.f : 1.f;
    a.stretch = (float)std::max(rec.v[kParam_Stretch] / 100.0, 0.01);
    a.amp = (float)rec.v[kParam_RippleAmplitude];
    const double wl = rec.v[kParam_RippleWavelength] < 2.0 ? 2.0 : rec.v[kParam_RippleWavelength];
    a.k = (float)(6.283185307179586 / wl);
    a.phase = aegl::WarpRad(rec.v[kParam_RipplePhase] + rec.v[kParam_RippleSpeed] * rec.time_sec);
    a.growth = (float)(rec.v[kParam_RippleGrowth] / 100.0 / 1000.0);  // percent per 1000 full-res px
    a.ds = 0.5f * (rec.dsx + rec.dsy);
    if (a.ds <= 0.f) a.ds = 1.f;
    a.inv_ds = 1.f / a.ds;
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_warp_mirror
