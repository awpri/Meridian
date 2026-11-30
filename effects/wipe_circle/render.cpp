// T0-12 MRD Circle Wipe — CPU render (transition engine, circle field).
#include "render.h"

#include <cmath>

#include "aegl/mrd_views.h"
#include "aegl/wipe_effect.h"
#include "effect_gen.h"

namespace fx_wipe_circle {
namespace {

template <class P>
void Run(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    mrd::CircleWipeArgs args = Decode(rec);
    args.origin_ax = ctx.origin_x;
    args.origin_ay = ctx.origin_y;
    args.origin_bx = ctx.origin2_x;
    args.origin_by = ctx.origin2_y;

    mrd::ConstView<P> b{};  // null view = transparent when no layer connected
    if (ctx.src2) b = aegl::SrcView<P>(ctx.src2);
    mrd::CircleWipeRender(aegl::SrcView<P>(ctx.src), b, aegl::DstView<P>(ctx.dst), args);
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

mrd::CircleWipeArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_wipe_circle_gen;
    mrd::CircleWipeArgs a;
    a.progress = (float)rec.v[kParam_Progress] / 100.f;
    a.softness = (float)rec.v[kParam_Softness] / 100.f;
    a.invert = rec.v[kParam_Invert] != 0.0;
    a.cx = (float)rec.v[kParam_Center];
    a.cy = (float)rec.v2[kParam_Center];

    // Field normalization: 1.0 at the FARTHEST layer corner from the center,
    // so progress 100% always covers the whole frame.
    float layer_w = (float)rec.ref_width * rec.dsx;
    float layer_h = (float)rec.ref_height * rec.dsy;
    if (layer_w < 1.f || layer_h < 1.f) {
        layer_w = (float)(rec.in_rect.right - rec.in_rect.left);
        layer_h = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    float maxd = 0.f;
    const float xs[2] = {0.f, layer_w};
    const float ys[2] = {0.f, layer_h};
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) {
            const float dx = xs[i] - a.cx;
            const float dy = ys[j] - a.cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d > maxd) maxd = d;
        }
    a.inv_maxdist = 1.f / (maxd > 1e-3f ? maxd : 1e-3f);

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
    return aegl::WipeEdgeTimeVarying(rec, fx_wipe_circle_gen::kWipeEdgeIdx);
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

}  // namespace fx_wipe_circle
