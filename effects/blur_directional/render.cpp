// T1-01 MRD Directional Blur — decode + pad + CPU render (gather engine, op 1).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"
#include "mrd/blur.h"

namespace fx_blur_directional {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    *pad_x = (int)std::ceil((float)a.i[1] * std::fabs(a.p[0])) + 2;
    *pad_y = (int)std::ceil((float)a.i[1] * std::fabs(a.p[1])) + 2;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_blur_directional_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_blur_directional_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 1;
    const double th = rec.v[kParam_Direction] * 0.017453292519943295;
    // Full-res unit direction -> render px (anisotropic downsample tilts it).
    const double vx = std::cos(th) * rec.dsx, vy = std::sin(th) * rec.dsy;
    const double len = std::sqrt(vx * vx + vy * vy);
    a.p[0] = len > 1e-9 ? (float)(vx / len) : 1.f;
    a.p[1] = len > 1e-9 ? (float)(vy / len) : 0.f;
    const double L = rec.v[kParam_BlurLength] * len;
    const int filt = (int)rec.v[kParam_Filter];
    a.i[0] = filt;
    const int ids[4] = {kParam_RedLength, kParam_GreenLength, kParam_BlueLength, kParam_AlphaLength};
    int R = 0;
    for (int c = 0; c < 4; ++c) {
        const float w = (float)(L * rec.v[ids[c]] / 100.0);
        a.p[2 + c] = w;
        R = std::max(R, mrd::BlurSupportRadius(w, (mrd::BlurFilter)filt));
    }
    a.i[1] = R;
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
        Clip,  // Repeat Edge Pixels keeps the result on the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_blur_directional
