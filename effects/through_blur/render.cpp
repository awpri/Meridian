// T8-30 MRD Through Blur — pad + CPU render (dissolve-through-X pattern:
// run the core renderer on BOTH inputs at envelope strength, then the
// premultiplied exact-endpoint crossfade).
#include "render.h"

#include <vector>

#include "aegl/mrd_views.h"
#include "mrd/convert.h"
#include "effect_gen.h"

namespace fx_through_blur {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const ThroughBlurSetup s = DecodeSetup(rec);
    *pad_x = s.radius_x;
    *pad_y = s.radius_y;
}

template <class P>
PF_Err RunDepth(const aegl::CpuCtx& ctx, const ThroughBlurSetup& s) {
    const mrd::View<P> dst = aegl::DstView<P>(ctx.dst);

    mrd::BlurArgs ba;
    ba.width_x = s.width_x;
    ba.width_y = s.width_y;
    ba.filter = mrd::BlurFilter::Gauss;
    ba.edge = mrd::EdgeMode::HoldFrame;  // no dark edges, no growth mid-transition
    ba.origin_x = ctx.origin_x;
    ba.origin_y = ctx.origin_y;

    // Multi-stage path in 32f at every depth (mrd/convert.h rule): blurred
    // intermediates are never quantized before the crossfade.
    const mrd::ConstView<P> srcA = aegl::SrcView<P>(ctx.src);
    const std::vector<mrd::PxF> af = mrd::ToFloat(srcA);
    mrd::FloatPlane ap(dst.w, dst.h);
    mrd::BlurRender(mrd::FloatView(af, srcA), ap.view(), ba);

    mrd::DissolveArgs dm;
    dm.mix = s.mix;  // A'/B' are dst-aligned: origins stay 0
    mrd::FloatPlane mixed(dst.w, dst.h);

    if (ctx.src2) {
        mrd::BlurArgs bb = ba;
        bb.origin_x = ctx.origin2_x;
        bb.origin_y = ctx.origin2_y;
        const mrd::ConstView<P> srcB = aegl::SrcView<P>(ctx.src2);
        const std::vector<mrd::PxF> bf = mrd::ToFloat(srcB);
        mrd::FloatPlane bp(dst.w, dst.h);
        mrd::BlurRender(mrd::FloatView(bf, srcB), bp.view(), bb);
        mrd::DissolveRender(ap.cview(), bp.cview(), mixed.view(), dm);
    } else {
        mrd::DissolveRender(ap.cview(), mrd::ConstView<mrd::PxF>{}, mixed.view(), dm);
    }
    mrd::StoreFromFloat(mixed.cview(), dst);
    return PF_Err_NONE;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const ThroughBlurSetup s = DecodeSetup(rec);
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

ThroughBlurSetup DecodeSetup(const aegl::Recipe& rec) {
    using namespace fx_through_blur_gen;
    ThroughBlurSetup s;
    const float p = (float)rec.v[kParam_Progress] / 100.f;
    s.mix = p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
    // Envelope peaks mid-transition; endpoints are strength 0 = exact copies.
    const float w = (float)rec.v[kParam_PeakBlur] * mrd::ThroughEnvelope(s.mix);
    s.width_x = w * rec.dsx;
    s.width_y = w * rec.dsy;
    s.radius_x = mrd::BlurSupportRadius(s.width_x, mrd::BlurFilter::Gauss);
    s.radius_y = mrd::BlurSupportRadius(s.width_y, mrd::BlurFilter::Gauss);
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

}  // namespace fx_through_blur
