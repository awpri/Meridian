// T0-11 MRD Edge Trace — pad + CPU render.
#include "render.h"

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_edge_trace {
namespace {

void Pad(const aegl::Recipe&, int* pad_x, int* pad_y) {
    *pad_x = 1;  // 3x3 Sobel apron
    *pad_y = 1;
}

bool ClipToInput(const aegl::Recipe&) {
    return true;  // edges never extend the layer
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::EdgeTraceArgs args = Decode(rec, ctx.origin_x, ctx.origin_y);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::EdgeTraceRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::EdgeTraceRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::EdgeTraceRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::EdgeTraceArgs Decode(const aegl::Recipe& rec, int ox, int oy) {
    using namespace fx_edge_trace_gen;
    mrd::EdgeTraceArgs a;
    a.strength = (float)rec.v[kParam_Strength] / 100.f;
    a.mode = (mrd::EdgeTraceMode)(int)rec.v[kParam_Mode];
    a.origin_x = ox;
    a.origin_y = oy;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad,
        RenderCpu,
#if MRD_HAS_METAL
        MetalSource(),
        kMetalKernelNames,
        kMetalKernelCount,
        RenderGpu,
#else
        nullptr,
        nullptr,
        0,
        nullptr,
#endif
        ClipToInput,
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_edge_trace
