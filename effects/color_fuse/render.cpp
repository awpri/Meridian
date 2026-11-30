// T5-04 MRD Look Blend — decode + CPU render (look engine; the catalog's
// ColorFuse: up to three looks in a LUT space, mrd/looks.h).
#include "render.h"

#include "aegl/look_effect.h"
#include "effect_gen.h"
#include "mrd/colorspace.h"

namespace fx_color_fuse {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunLookCpu(ctx, Decode(rec));
}

int SpaceIndex(double v) {
    const int i = (int)v - 1;
    return i < 0 ? 0 : (i >= mrd::kCsSpaceCount ? mrd::kCsSpaceCount - 1 : i);
}

}  // namespace

mrd::LookArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_color_fuse_gen;
    mrd::LookArgs a;
    const int hi = SpaceIndex(rec.v[kParam_HostSpace]), li = SpaceIndex(rec.v[kParam_LutSpace]);
    const mrd::CsSpace &host = mrd::kCsSpaces[hi], &lut = mrd::kCsSpaces[li];
    a.host_tf = host.transfer;
    a.lut_tf = lut.transfer;
    a.convert = hi != li ? 1 : 0;
    double m[9];
    mrd::CsGamutMatrix(host.gamut, lut.gamut, mrd::kAdaptBradford, m);
    for (int k = 0; k < 9; ++k) a.to_lut[k] = (float)m[k];
    mrd::CsGamutMatrix(lut.gamut, host.gamut, mrd::kAdaptBradford, m);
    for (int k = 0; k < 9; ++k) a.to_host[k] = (float)m[k];
    const double looks[3] = {rec.v[kParam_Look1], rec.v[kParam_Look2], rec.v[kParam_Look3]};
    const double mixes[3] = {rec.v[kParam_Mix1], rec.v[kParam_Mix2], rec.v[kParam_Mix3]};
    for (int k = 0; k < mrd::kLookSlots; ++k) {
        a.mix[k] = (float)(mixes[k] / 100.0);
        a.look[k] = a.mix[k] != 0.f ? (int)looks[k] - 1 : 0;  // popup 1 = None; Mix 0 = no look (exact)
    }
    a.amount = (float)(rec.v[kParam_Amount] / 100.0);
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

}  // namespace fx_color_fuse
