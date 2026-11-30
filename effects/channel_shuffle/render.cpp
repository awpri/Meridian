// T5-12 MRD Channel Shuffle — decode + CPU render (color-op engine, op in Decode).
#include "render.h"

#include <cmath>

#include "aegl/colorop_effect.h"
#include "effect_gen.h"

namespace fx_channel_shuffle {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunColorOpCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ColorOpArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_channel_shuffle_gen;
    mrd::ColorOpArgs a;
    aegl::FillColorOpPlacement(a, rec);
    a.op = mrd::kOpChannelShuffle;
    a.i[0] = (int)rec.v[kParam_RedFrom];
    a.i[1] = (int)rec.v[kParam_GreenFrom];
    a.i[2] = (int)rec.v[kParam_BlueFrom];
    a.i[3] = (int)rec.v[kParam_AlphaFrom];
    a.p[0] = (float)(rec.v[kParam_RedScale] / 100.0);
    a.p[1] = (float)(rec.v[kParam_GreenScale] / 100.0);
    a.p[2] = (float)(rec.v[kParam_BlueScale] / 100.0);
    a.p[3] = (float)(rec.v[kParam_AlphaScale] / 100.0);
    a.p[4] = (float)(rec.v[kParam_RedOffset] / 100.0);
    a.p[5] = (float)(rec.v[kParam_GreenOffset] / 100.0);
    a.p[6] = (float)(rec.v[kParam_BlueOffset] / 100.0);
    a.p[7] = (float)(rec.v[kParam_AlphaOffset] / 100.0);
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

}  // namespace fx_channel_shuffle
