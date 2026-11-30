// T8-12 MRD Line Wipe — CPU render (transition engine, directional field).
#include "render.h"

#include <cmath>

#include "aegl/mrd_views.h"
#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_line {
namespace {

template <class P>
void Run(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::LineWipeArgs args = Decode(rec);
    args.origin_ax = ctx.origin_x;
    args.origin_ay = ctx.origin_y;
    args.origin_bx = ctx.origin2_x;
    args.origin_by = ctx.origin2_y;

    mrd::ConstView<P> b{};  // null view = transparent when no layer connected
    if (ctx.src2) b = aegl::SrcView<P>(ctx.src2);
    mrd::LineWipeRender(aegl::SrcView<P>(ctx.src), b, aegl::DstView<P>(ctx.dst), args);
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:  Run<mrd::Px8>(ctx, rec); return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:  Run<mrd::Px16>(ctx, rec); return PF_Err_NONE;
        case PF_PixelFormat_ARGB128: Run<mrd::PxF>(ctx, rec); return PF_Err_NONE;
        default: return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::LineWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_line_gen;
    mrd::LineWipeArgs a;
    a.progress = (float)rec.v[kParam_Progress] / 100.f;
    a.softness = (float)rec.v[kParam_Softness] / 100.f;
    a.invert = rec.v[kParam_Invert] != 0.0;

    // Travel direction: 0 degrees wipes downward, 90 wipes left -> right.
    const float rad = (float)rec.v[kParam_Angle] * 0.01745329251994f;
    a.dx = std::sin(rad);
    a.dy = std::cos(rad);

    // Normalize the projection over the layer frame's corners so progress
    // 0..1 always spans the whole frame regardless of angle.
    float layer_w = (float)rec.ref_width * rec.dsx;
    float layer_h = (float)rec.ref_height * rec.dsy;
    if (layer_w < 1.f || layer_h < 1.f) {
        layer_w = (float)(rec.in_rect.right - rec.in_rect.left);
        layer_h = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    float pmin = 0.f, pmax = 0.f;
    const float xs[2] = {0.f, layer_w};
    const float ys[2] = {0.f, layer_h};
    bool first = true;
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) {
            const float p = xs[i] * a.dx + ys[j] * a.dy;
            if (first || p < pmin) pmin = p;
            if (first || p > pmax) pmax = p;
            first = false;
        }
    a.proj_min = pmin;
    a.inv_proj_range = 1.f / (pmax - pmin > 1e-3f ? pmax - pmin : 1e-3f);

    {  // the edge block: border, glow, direction, auto transition (aegl/wipe_effect.h)
        float edge_w, edge_h;
        aegl::WipeLayerDims(rec, &edge_w, &edge_h);
        aegl::FillWipeEdge(rec, kWipeEdgeIdx, edge_w, edge_h, &a.progress, &a.e);
    }
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    return a;
}

static bool WipeTimeVarying(const aegl::Recipe& rec) {
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_line_gen::kWipeEdgeIdx);
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr,  // pointwise mix: no apron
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
        nullptr,  // clip_output_to_input (result = union of inputs)
        WipeTimeVarying,  // time_varying: Auto Transition, a boiling glow
    };
    return h;
}

}  // namespace fx_wipe_line
