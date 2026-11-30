// T1-15 MRD Kernel Convolve — decode + pad + CPU render (kernel-layer convolution).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/convolve_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_kernel_convolve {
namespace {

// Global: the kernel layer is mapped whole onto the kernel grid.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunConvolveCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ConvolveArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_kernel_convolve_gen;
    mrd::ConvolveArgs a;
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    a.r = std::min(std::max((int)std::lround(0.5 * (rec.v[kParam_Size] * ds - 1.0)), 0), mrd::kConvolveMaxRadius);
    a.kind = std::min(std::max((int)rec.v[kParam_KernelFrom] - 1, 0), 2);
    a.invert = rec.v[kParam_InvertKernel] != 0.0 ? 1 : 0;
    a.gamma = std::max((float)(rec.v[kParam_Highlights] / 100.0), 1.f);
    a.gain = (float)(rec.v[kParam_Brightness] / 100.0);
    a.mix = (float)(rec.v[kParam_Mix] / 100.0);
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
        nullptr,  // the kernel layer may be any size
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_kernel_convolve
