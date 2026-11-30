// T8-67 MRD Lightning From Edges — decode + pad + CPU render (zap-fan engine).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/warp_effect.h"
#include "aegl/zapfan_effect.h"
#include "effect_gen.h"
#include "mrd/noise.h"

namespace fx_zap_from {
namespace {

// Global pad: the edge search sees the whole object layer whatever the ROI.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunZapFanCpu(ctx, Decode(rec));
}

bool TimeVarying(const aegl::Recipe& rec) {
    using namespace fx_zap_from_gen;
    return rec.v[kParam_WiggleSpeed] != 0.0 || rec.v[kParam_EndpointRate] != 0.0;
}

}  // namespace

mrd::ZapFanArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_zap_from_gen;
    mrd::ZapFanArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lw = std::max((int)lw, 1);
    a.lh = std::max((int)lh, 1);
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    a.mode = 2;
    a.len = std::max((float)rec.v[kParam_BoltLength], 1.f) * ds;
    a.spread = (float)(rec.v[kParam_Spread] * 0.017453292519943295);
    a.n = std::min(std::max((int)std::lround(rec.v[kParam_Bolts]), 1), mrd::kZapFanMax);
    a.use_luma = (int)rec.v[kParam_EdgesFrom] == 2 ? 1 : 0;
    a.thr = (float)(rec.v[kParam_Threshold] / 100.0);
    a.blur = std::min(std::max((int)std::lround(std::max(rec.v[kParam_BlurObject], 0.0) * ds), 0), mrd::kZapFanMaxBlur);
    a.gx = 48;
    a.gy = 36;
    a.amp = std::max((float)rec.v[kParam_Amplitude], 0.f) * ds;
    a.cell = std::max((float)rec.v[kParam_DetailSize] * ds, 1.f);
    a.oct = std::min(std::max((int)std::lround(rec.v[kParam_Detail]), 1), 6);
    a.gain = std::min(std::max((float)(rec.v[kParam_Jaggedness] / 100.0), 0.1f), 0.9f);
    a.tau = (float)(rec.time_sec * rec.v[kParam_WiggleSpeed]);
    a.wc = std::max((float)rec.v[kParam_CoreWidth], 0.1f) * ds;
    a.wg = std::max((float)rec.v[kParam_GlowWidth], 0.1f) * ds;
    a.ci = (float)(rec.v[kParam_CoreIntensity] / 100.0);
    a.gi = (float)(rec.v[kParam_GlowIntensity] / 100.0);
    for (int c = 0; c < 3; ++c) a.col[c] = rec.col[kParam_GlowColor][c];
    uint32_t salt = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    if (rec.v[kParam_EndpointRate] > 0.0) {
        // New edge points every 1 / rate seconds.
        const double beat = std::floor(rec.time_sec * rec.v[kParam_EndpointRate]);
        salt ^= (uint32_t)(mrd::Hash01((uint32_t)(int32_t)beat, 77u, salt) * 4294967040.f);
    }
    a.salt = salt;
    a.only = rec.v[kParam_GlowOnly] != 0.0 ? 1 : 0;
    a.show = (int)rec.v[kParam_Show];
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
        aegl::WarpClip,  // bolts stay on the layer (global pad for the edge search)
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_zap_from
