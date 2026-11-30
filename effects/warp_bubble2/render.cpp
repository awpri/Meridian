// T3-06 MRD Bubble Warp 2 — pad + CPU render (warp engine).
#include "render.h"

#include <cmath>

#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_warp_bubble2 {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    using namespace fx_warp_bubble2_gen;
    const float disp = (float)(rec.v[kParam_Amplitude] + rec.v[kParam_Amplitude2]);
    aegl::WarpBoundedPad(rec, disp * rec.dsx, disp * rec.dsy, rec.v[kParam_Edges], pad_x, pad_y);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunWarpCpu(ctx, Decode(rec), mrd::BubbleWarpRender<mrd::Px8>, mrd::BubbleWarpRender<mrd::Px16>,
                            mrd::BubbleWarpRender<mrd::PxF>);
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_warp_bubble2_gen;
    return rec.v[kParam_ShiftSpeedX] != 0.0 || rec.v[kParam_ShiftSpeedY] != 0.0 || rec.v[kParam_ShiftSpeedX2] != 0.0 || rec.v[kParam_ShiftSpeedY2] != 0.0;
}

}  // namespace

mrd::BubbleWarpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_warp_bubble2_gen;
    mrd::BubbleWarpArgs a;
    aegl::FillWarpCommon(a.c, rec, rec.v[kParam_Edges], rec.v[kParam_Antialias] != 0.0);
    a.dsx = rec.dsx > 0.f ? rec.dsx : 1.f;
    a.dsy = rec.dsy > 0.f ? rec.dsy : 1.f;
    a.inv_dsx = 1.f / a.dsx;
    a.inv_dsy = 1.f / a.dsy;
    a.count = 2;
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    a.amp[0] = (float)rec.v[kParam_Amplitude];
    a.cell[0] = (float)(rec.v[kParam_Size] < 4.0 ? 4.0 : rec.v[kParam_Size]);
    a.octaves[0] = (int)std::floor(rec.v[kParam_Detail] + 0.5);
    a.octaves[0] = a.octaves[0] < 1 ? 1 : (a.octaves[0] > 6 ? 6 : a.octaves[0]);
    a.shx[0] = (float)(rec.v[kParam_ShiftSpeedX] * rec.time_sec);
    a.shy[0] = (float)(rec.v[kParam_ShiftSpeedY] * rec.time_sec);
    a.salt[0] = seed + 0u * 0x9E3779B9u;
    a.amp[1] = (float)rec.v[kParam_Amplitude2];
    a.cell[1] = (float)(rec.v[kParam_Size2] < 4.0 ? 4.0 : rec.v[kParam_Size2]);
    a.octaves[1] = (int)std::floor(rec.v[kParam_Detail2] + 0.5);
    a.octaves[1] = a.octaves[1] < 1 ? 1 : (a.octaves[1] > 6 ? 6 : a.octaves[1]);
    a.shx[1] = (float)(rec.v[kParam_ShiftSpeedX2] * rec.time_sec);
    a.shy[1] = (float)(rec.v[kParam_ShiftSpeedY2] * rec.time_sec);
    a.salt[1] = seed + 1u * 0x9E3779B9u;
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

}  // namespace fx_warp_bubble2
