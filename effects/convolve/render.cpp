// T1-14 MRD Convolve — decode + pad + CPU render (gather engine, op 4).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/gather_effect.h"
#include "effect_gen.h"

namespace fx_convolve {
namespace {

// Built-in 5x5 kernels (row-major; the 3x3 ones sit in the middle).
constexpr float kPresets[8][25] = {
    // Blur 3x3
    {0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0},
    // Gaussian 5x5
    {1, 4, 6, 4, 1, 4, 16, 24, 16, 4, 6, 24, 36, 24, 6, 4, 16, 24, 16, 4, 1, 4, 6, 4, 1},
    // Sharpen
    {0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 0, -1, 5, -1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0},
    // Sharpen More
    {0, 0, 0, 0, 0, 0, -1, -1, -1, 0, 0, -1, 9, -1, 0, 0, -1, -1, -1, 0, 0, 0, 0, 0, 0},
    // Edge Detect (Laplacian)
    {0, 0, 0, 0, 0, 0, -1, -1, -1, 0, 0, -1, 8, -1, 0, 0, -1, -1, -1, 0, 0, 0, 0, 0, 0},
    // Emboss
    {0, 0, 0, 0, 0, 0, -2, -1, 0, 0, 0, -1, 1, 1, 0, 0, 0, 1, 2, 0, 0, 0, 0, 0, 0},
    // Sobel Horizontal
    {0, 0, 0, 0, 0, 0, -1, 0, 1, 0, 0, -2, 0, 2, 0, 0, -1, 0, 1, 0, 0, 0, 0, 0, 0},
    // Sobel Vertical
    {0, 0, 0, 0, 0, 0, -1, -2, -1, 0, 0, 0, 0, 0, 0, 0, 1, 2, 1, 0, 0, 0, 0, 0, 0},
};

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const mrd::GatherArgs a = Decode(rec);
    (void)a;
    *pad_x = 3;
    *pad_y = 3;
}

bool Clip(const aegl::Recipe& rec) {
    return rec.v[fx_convolve_gen::kParam_RepeatEdgePixels] != 0.0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGatherCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GatherArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_convolve_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, rec.v[kParam_RepeatEdgePixels] != 0.0);
    a.op = 4;
    const int ids[25] = {kParam_M11, kParam_M12, kParam_M13, kParam_M14, kParam_M15, kParam_M21, kParam_M22, kParam_M23, kParam_M24, kParam_M25, kParam_M31, kParam_M32, kParam_M33, kParam_M34, kParam_M35, kParam_M41, kParam_M42, kParam_M43, kParam_M44, kParam_M45, kParam_M51, kParam_M52, kParam_M53, kParam_M54, kParam_M55};
    const int preset = (int)rec.v[kParam_Preset];
    float sum = 0.f;
    for (int k = 0; k < 25; ++k) {
        a.p[k] = preset >= 2 && preset <= 9 ? kPresets[preset - 2][k] : (float)rec.v[ids[k]];
        sum += a.p[k];
    }
    double scale = rec.v[kParam_Scale] / 100.0;
    if (rec.v[kParam_Normalize] != 0.0 && std::fabs(sum) > 1e-6f) scale /= sum;
    a.p[25] = (float)scale;
    a.p[26] = (float)(rec.v[kParam_Offset] / 100.0);
    a.i[0] = (int)rec.v[kParam_Alpha] == 2 ? 2 : 1;
    a.i[1] = rec.v[kParam_AbsoluteValue] != 0.0 ? 1 : 0;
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

}  // namespace fx_convolve
