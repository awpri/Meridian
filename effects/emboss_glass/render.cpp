// T4-10 MRD Emboss Glass — decode + pad + CPU render (relief engine, mode 4).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_emboss_glass {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_emboss_glass_gen;
    mrd::ReliefArgs a;
    a.mode = 4;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_BumpsSmooth], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    // Central difference over 2 render px -> full-res slope, x Bump Height.
    a.gx = (float)rec.v[kParam_BumpHeight] * 0.5f * rec.dsx;
    a.gy = (float)rec.v[kParam_BumpHeight] * 0.5f * rec.dsy;
    // Light Direction: where the light comes from (0 = top, clockwise).
    const double az = rec.v[kParam_LightDirection] * 0.017453292519943295;
    const double el = std::min(std::max(rec.v[kParam_LightElevation], 1.0), 90.0) * 0.017453292519943295;
    a.lx = (float)(std::sin(az) * std::cos(el));
    a.ly = (float)(-std::cos(az) * std::cos(el));
    a.lz = (float)std::sin(el);
    const double hn = std::sqrt((double)a.lx * a.lx + (double)a.ly * a.ly + (a.lz + 1.0) * (a.lz + 1.0));
    a.hx = (float)(a.lx / hn);
    a.hy = (float)(a.ly / hn);
    a.hz = (float)((a.lz + 1.0) / hn);
    a.ambient = std::min(std::max((float)(rec.v[kParam_Ambient] / 100.0), 0.f), 1.f);
    a.disp = (float)rec.v[kParam_Distort] * ds;
    const float ch = std::min(std::max((float)(rec.v[kParam_Dispersion] / 100.0), 0.f), 1.f);
    a.kr = 1.f - ch;
    a.kb = 1.f + ch;
    a.ks = (float)(rec.v[kParam_Specular] / 100.0);
    a.shin = std::max((float)rec.v[kParam_Shininess], 1.f);
    a.spec_flat = std::pow(a.hz, a.shin);
    a.sr = rec.col[kParam_HighlightColor][0];
    a.sg = rec.col[kParam_HighlightColor][1];
    a.sb = rec.col[kParam_HighlightColor][2];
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

}  // namespace fx_emboss_glass
