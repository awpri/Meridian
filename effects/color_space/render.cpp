// T5-17 MRD Color Space — decode + CPU render (color-op engine op 22; the
// catalog's OCIOTransform on built-in spaces, mrd/colorspace.h).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"
#include "mrd/colorspace.h"

namespace fx_color_space {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

const mrd::CsSpace& Space(double v) {
    const int i = (int)v - 1;
    return mrd::kCsSpaces[i < 0 ? 0 : (i >= mrd::kCsSpaceCount ? mrd::kCsSpaceCount - 1 : i)];
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_color_space_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpColorSpace;
    const mrd::CsSpace& in = Space(rec.v[kParam_InputSpace]);
    const mrd::CsSpace& out = Space(rec.v[kParam_OutputSpace]);
    a.i[0] = in.transfer;
    a.i[1] = out.transfer;
    a.i[2] = (int)rec.v[kParam_Clamp];
    double m[9];
    mrd::CsGamutMatrix(in.gamut, out.gamut, (int)rec.v[kParam_Adaptation], m);
    for (int k = 0; k < 9; ++k) a.p[k] = (float)m[k];
    a.p[9] = (float)std::exp2(rec.v[kParam_Exposure]);
    a.p[10] = (float)(rec.v[kParam_Amount] / 100.0);
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // clip_output_to_input
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_color_space
