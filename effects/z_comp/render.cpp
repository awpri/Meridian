// T5-11 MRD Z Comp — decode + CPU render (depth compositing).
#include "render.h"

#include "aegl/depth_source.h"
#include "aegl/zcomp_effect.h"
#include "effect_gen.h"

namespace fx_z_comp {
namespace {

// Frames besides the current one: only the estimates look at other times (this layer's and Layer B's).
int Frames(const aegl::Recipe& rec, int* off, int max) {
    return aegl::DepthSourceFrames(Source(rec), aegl::kDepthEstimateRadius, off, max);
}

// Both depths are estimated from whole layers (mrd/depth.h), so the checkout grows to the layer; the output never grows.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    *pad_x = 0;
    *pad_y = 0;
    aegl::DepthSourcePad(rec, Source(rec), pad_x, pad_y);
}

void Grow(const aegl::Recipe&, int* grow_x, int* grow_y) {
    *grow_x = 0;
    *grow_y = 0;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::ZCompArgs a = Decode(rec);
    const int source = Source(rec);
    if (!aegl::DepthSourceEstimated(source)) return aegl::RunZCompCpu(ctx, a);
    // Depth A = the estimate of this layer (aux 0), Depth B = the estimate of Layer B (aux 1; an unconnected B has none).
    return aegl::WithEstimatedDepthCpu(
        ctx, rec, source,
        [&](const aegl::CpuCtx& ca) {
            return aegl::WithEstimatedDepthCpu(
                ca, rec, source, [&](const aegl::CpuCtx& cb) { return aegl::RunZCompCpu(cb, a); },
                aegl::kDepthOfLayerB, 1);
        },
        aegl::kDepthOfInput, 0);
}

}  // namespace

int Source(const aegl::Recipe& rec) {
    using namespace fx_z_comp_gen;
    switch ((int)rec.v[kParam_DepthSource]) {
        case 2: return aegl::kDepthSrcClassic;
        case 3: return aegl::kDepthSrcAI;
        default: return aegl::kDepthSrcLayer;  // Depth Layers: what the effect always did
    }
}

const aegl::TimeHooks& Time() {
    static const aegl::TimeHooks t = {Frames};
    return t;
}

mrd::ZCompArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_z_comp_gen;
    mrd::ZCompArgs a;
    a.invert = (int)rec.v[kParam_DepthIs] == 2 ? 1 : 0;
    a.offset = (float)(rec.v[kParam_OffsetA] / 100.0);
    a.soft = (float)(rec.v[kParam_Softness] / 100.0);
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
        nullptr,  // either layer may be visible anywhere it has pixels
        nullptr,  // time_varying
        Grow,     // the output never grows past the layers, whatever the checkout
    };
    return h;
}

}  // namespace fx_z_comp
