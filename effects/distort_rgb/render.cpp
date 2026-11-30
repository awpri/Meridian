// T3-04 MRD Distort RGB — decode + pad + CPU render (relief engine, mode 4).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_distort_rgb {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_distort_rgb_gen;
    return (int)rec.v[kParam_LensSource] == 2 && rec.v[kParam_EvolutionSpeed] != 0.0;
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_distort_rgb_gen;
    mrd::ReliefArgs a;
    a.mode = 4;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    a.lens_noise = (int)rec.v[kParam_LensSource] == 2 ? 1 : 0;
    const float sig = std::max((float)rec.v[kParam_LensSmooth], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    a.noise_cell = std::max((float)rec.v[kParam_NoiseSize], 2.f);
    a.noise_oct = std::min(std::max((int)(rec.v[kParam_NoiseDetail] + 0.5), 1), 8);
    a.noise_evo = (float)(rec.v[kParam_Evolution] + rec.time_sec * rec.v[kParam_EvolutionSpeed]);
    a.noise_salt = (uint32_t)((int32_t)rec.v[kParam_NoiseSeed] * 9973);
    // Central difference -> full-res slope x Lens Height; a noise lens's
    // gentle slopes (~1/Noise Size) are rescaled so Lens Height means the same.
    const float hs = (float)rec.v[kParam_LensHeight] * (a.lens_noise ? a.noise_cell / 16.f : 1.f);
    a.gx = hs * 0.5f * rec.dsx;
    a.gy = hs * 0.5f * rec.dsy;
    a.ambient = 1.f;  // pure refraction: no shading
    a.disp = (float)rec.v[kParam_Refraction] * ds;
    a.kr = (float)(rec.v[kParam_RedAmount] / 100.0);
    a.kg = (float)(rec.v[kParam_GreenAmount] / 100.0);
    a.kb = (float)(rec.v[kParam_BlueAmount] / 100.0);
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
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_distort_rgb
