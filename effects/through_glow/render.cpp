// T8-40 MRD Through Glow — pad + CPU render (dissolve-through-X pattern).
// Endpoint exactness: glow's premultiply round-trip is not a bit-pure copy
// even at intensity 0, so strength 0 (exactly the 0%/100% frames, where the
// envelope is exactly 0) takes the plain-dissolve fast path instead.
#include "render.h"

#include <vector>

#include "aegl/mrd_views.h"
#include "mrd/convert.h"
#include "effect_gen.h"

namespace fx_through_glow {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const ThroughGlowSetup s = DecodeSetup(rec);
    *pad_x = s.radius_x;
    *pad_y = s.radius_y;
}

template <class P>
PF_Err RunDepth(const aegl::CpuCtx& ctx, const ThroughGlowSetup& s) {
    const mrd::View<P> dst = aegl::DstView<P>(ctx.dst);

    if (s.args.intensity <= 0.f) {
        mrd::DissolveArgs dm;
        dm.mix = s.mix;
        dm.origin_ax = ctx.origin_x;
        dm.origin_ay = ctx.origin_y;
        dm.origin_bx = ctx.origin2_x;
        dm.origin_by = ctx.origin2_y;
        if (ctx.src2) {
            mrd::DissolveRender(aegl::SrcView<P>(ctx.src), aegl::SrcView<P>(ctx.src2), dst,
                                dm);
        } else {
            mrd::DissolveRender(aegl::SrcView<P>(ctx.src), mrd::ConstView<P>{}, dst, dm);
        }
        return PF_Err_NONE;
    }

    // Multi-stage path in 32f at every depth (mrd/convert.h rule): glowed
    // intermediates are never quantized or clamped before the crossfade.
    const mrd::ConstView<P> srcA = aegl::SrcView<P>(ctx.src);
    const std::vector<mrd::PxF> af = mrd::ToFloat(srcA);
    mrd::FloatPlane ap(dst.w, dst.h);
    mrd::GlowArgs ga = s.args;
    ga.origin_x = ctx.origin_x;
    ga.origin_y = ctx.origin_y;
    mrd::GlowRender(mrd::FloatView(af, srcA), ap.view(), ga);

    mrd::DissolveArgs dm;
    dm.mix = s.mix;  // A'/B' are dst-aligned: origins stay 0
    mrd::FloatPlane mixed(dst.w, dst.h);

    if (ctx.src2) {
        const mrd::ConstView<P> srcB = aegl::SrcView<P>(ctx.src2);
        const std::vector<mrd::PxF> bf = mrd::ToFloat(srcB);
        mrd::FloatPlane bp(dst.w, dst.h);
        mrd::GlowArgs gb = s.args;
        gb.origin_x = ctx.origin2_x;
        gb.origin_y = ctx.origin2_y;
        mrd::GlowRender(mrd::FloatView(bf, srcB), bp.view(), gb);
        mrd::DissolveRender(ap.cview(), bp.cview(), mixed.view(), dm);
    } else {
        mrd::DissolveRender(ap.cview(), mrd::ConstView<mrd::PxF>{}, mixed.view(), dm);
    }
    mrd::StoreFromFloat(mixed.cview(), dst);
    return PF_Err_NONE;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const ThroughGlowSetup s = DecodeSetup(rec);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return RunDepth<mrd::Px8>(ctx, s);
        case PF_PixelFormat_ARGB64:
            return RunDepth<mrd::Px16>(ctx, s);
        case PF_PixelFormat_ARGB128:
            return RunDepth<mrd::PxF>(ctx, s);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

ThroughGlowSetup DecodeSetup(const aegl::Recipe& rec) {
    using namespace fx_through_glow_gen;
    ThroughGlowSetup s;
    const float p = (float)rec.v[kParam_Progress] / 100.f;
    s.mix = p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
    s.args.threshold = (float)rec.v[kParam_Threshold];
    const float width = (float)rec.v[kParam_Width];
    s.args.width_x = width * rec.dsx;
    s.args.width_y = width * rec.dsy;
    s.args.intensity =
        (float)rec.v[kParam_PeakIntensity] / 100.f * mrd::ThroughEnvelope(s.mix);
    s.args.mode = (mrd::GlowMode)(int)rec.v[kParam_Mode];
    s.radius_x = mrd::BlurSupportRadius(s.args.width_x, mrd::BlurFilter::Gauss);
    s.radius_y = mrd::BlurSupportRadius(s.args.width_y, mrd::BlurFilter::Gauss);
    return s;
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
        nullptr,  // clip_output_to_input — clipping would drop the B side
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_through_glow
