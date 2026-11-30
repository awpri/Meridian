// T3-20 MRD Waves 2 — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_waves2 {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_waves2_gen;
    const float disp = (float)(rec.v[kParam_Amplitude] + rec.v[kParam_Amplitude2]);
    aegl::WarpBoundedPad(rec, disp * rec.dsx, disp * rec.dsy, rec.v[kParam_Edges], pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::WavesWarpRender<mrd::Px8>, mrd::WavesWarpRender<mrd::Px16>,
                            mrd::WavesWarpRender<mrd::PxF>);
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_warp_waves2_gen;
    return rec.v[kParam_PhaseSpeed] != 0.0 || rec.v[kParam_PhaseSpeed2] != 0.0;
}

}  // namespace

mrd::WavesWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_waves2_gen;
    mrd::WavesWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    const float inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    const float inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    a.inv_dsx = inv_dsx;
    a.inv_dsy = inv_dsy;
    a.count = 2;
    const bool longitudinal = (int)rec.v[kParam_WaveType] == 2;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    {
        // Travel direction: 0 deg = down, 90 deg = right (line-wipe convention).
        const double d = rec.v[kParam_Direction] * 0.017453292519943295;
        a.dx[0] = (float)std::sin(d);
        a.dy[0] = (float)std::cos(d);
        a.nx[0] = longitudinal ? a.dx[0] : -a.dy[0];
        a.ny[0] = longitudinal ? a.dy[0] : a.dx[0];
        const double wl = rec.v[kParam_Wavelength] < 2.0 ? 2.0 : rec.v[kParam_Wavelength];
        a.k[0] = (float)(6.283185307179586 / wl);
        a.phase[0] = aegl::WarpRad(rec.v[kParam_Phase] + rec.v[kParam_PhaseSpeed] * rec.time_sec);
        a.amp[0] = (float)rec.v[kParam_Amplitude] * ds;
    }
    {
        // Travel direction: 0 deg = down, 90 deg = right (line-wipe convention).
        const double d = rec.v[kParam_Direction2] * 0.017453292519943295;
        a.dx[1] = (float)std::sin(d);
        a.dy[1] = (float)std::cos(d);
        a.nx[1] = longitudinal ? a.dx[1] : -a.dy[1];
        a.ny[1] = longitudinal ? a.dy[1] : a.dx[1];
        const double wl = rec.v[kParam_Wavelength2] < 2.0 ? 2.0 : rec.v[kParam_Wavelength2];
        a.k[1] = (float)(6.283185307179586 / wl);
        a.phase[1] = aegl::WarpRad(rec.v[kParam_Phase2] + rec.v[kParam_PhaseSpeed2] * rec.time_sec);
        a.amp[1] = (float)rec.v[kParam_Amplitude2] * ds;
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
        aegl::WarpClip,  // warps never grow the layer
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_warp_waves2
