// T5-10 MRD Set Matte — decode + pad + CPU render (relief engine, mode 13).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_set_matte {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunReliefCpu(ctx, Decode(rec));
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_set_matte_gen;
    mrd::ReliefArgs a;
    a.mode = 13;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_Feather], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    // Blur + levels: Softness is the ramp width, Choke moves its center
    // (positive shrinks the matte, negative spreads it).
    const float t = 0.5f + (float)(rec.v[kParam_Choke] / 200.0);
    const float s = std::max((float)(rec.v[kParam_Softness] / 100.0), 1e-3f);
    a.lo[0] = t - 0.5f * s;
    a.hi[0] = t + 0.5f * s;
    a.matte_invert = rec.v[kParam_Invert] != 0.0 ? 1 : 0;
    a.show_matte = (int)rec.v[kParam_View] == 2 ? 1 : 0;
    a.matte_luma = (int)rec.v[kParam_MatteChannel] == 2 ? 1 : 0;
    a.matte_multiply = (int)rec.v[kParam_Combine] == 2 ? 1 : 0;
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

}  // namespace fx_set_matte
