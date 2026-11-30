// T2-22 MRD Relight — decode + pad + CPU render (relief engine, mode 18).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_relight {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_relight_gen;
    mrd::ReliefArgs a;
    a.mode = 18;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_HeightSmooth], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.gx = (float)rec.v[kParam_BumpHeight] * 0.5f * rec.dsx;
    a.gy = (float)rec.v[kParam_BumpHeight] * 0.5f * rec.dsy;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.nlights = rec.v[kParam_Light2Enable] != 0.0 ? 2 : 1;
    a.lp[0][0] = (float)rec.v[kParam_Light1Position];
    a.lp[0][1] = (float)rec.v2[kParam_Light1Position];
    a.lp[0][2] = (float)rec.v[kParam_Light1Height] * ds;
    for (int c = 0; c < 3; ++c) a.lc[0][c] = rec.col[kParam_Light1Color][c] * (float)(rec.v[kParam_Light1Intensity] / 100.0);
    a.lp[1][0] = (float)rec.v[kParam_Light2Position];
    a.lp[1][1] = (float)rec.v2[kParam_Light2Position];
    a.lp[1][2] = (float)rec.v[kParam_Light2Height] * ds;
    for (int c = 0; c < 3; ++c) a.lc[1][c] = rec.col[kParam_Light2Color][c] * (float)(rec.v[kParam_Light2Intensity] / 100.0);
    a.ambient = (float)(rec.v[kParam_Ambient] / 100.0);
    a.lfall = std::max((float)rec.v[kParam_FalloffDistance], 1.f) * ds;
    a.ks = (float)(rec.v[kParam_Specular] / 100.0);
    a.shin = std::max((float)rec.v[kParam_Shininess], 1.f);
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

}  // namespace fx_relight
