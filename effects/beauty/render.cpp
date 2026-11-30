// T5-14 MRD Beauty — decode + pad + CPU render (relief engine, mode 17).
#include "render.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "aegl/mrd_views.h"
#include "aegl/relief_effect.h"
#include "effect_gen.h"

namespace fx_beauty {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::ReliefPad(Decode(rec), pad_x, pad_y); }

// The Matte (the layer param) never reaches the relief engine, which would
// read it as its Bumps plane: the engine sees no second input, then the
// result is mixed over the source by the matte (MrdBeautyMatte on the GPU).
// With a matte the CPU renders the relief into float and mixes before the
// one store, as the GPU does (storing first would clamp out-of-range values
// before the mix).
template <class P>
void BeautyWithMatte(const aegl::CpuCtx& ctx, mrd::ReliefArgs a, int use_alpha, int show) {
    const mrd::ConstView<P> s = aegl::SrcView<P>(ctx.src), mt = aegl::SrcView<P>(ctx.src2);
    const mrd::View<P> d = aegl::DstView<P>(ctx.dst);
    std::vector<mrd::PxF> sf((size_t)s.w * s.h), rf((size_t)d.w * d.h);
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x)
            sf[(size_t)y * s.w + x] = mrd::Traits<mrd::PxF>::store(mrd::Traits<P>::load(s.at(x, y)));
    a.origin_x = ctx.origin_x;
    a.origin_y = ctx.origin_y;
    a.origin2_x = 0;
    a.origin2_y = 0;
    a.has_bumps = 0;
    mrd::ReliefRender(mrd::ConstView<mrd::PxF>{sf.data(), s.w, s.h, (std::ptrdiff_t)(s.w * sizeof(mrd::PxF))},
                      mrd::ConstView<mrd::PxF>{},
                      mrd::View<mrd::PxF>{rf.data(), d.w, d.h, (std::ptrdiff_t)(d.w * sizeof(mrd::PxF))}, a);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            const int sx = x + ctx.origin_x, sy = y + ctx.origin_y;
            const int mx = x + ctx.origin2_x, my = y + ctx.origin2_y;
            const mrd::F4 S = sx >= 0 && sy >= 0 && sx < s.w && sy < s.h ? mrd::Traits<P>::load(s.at(sx, sy)) : mrd::F4{};
            const mrd::F4 M = mx >= 0 && my >= 0 && mx < mt.w && my < mt.h ? mrd::Traits<P>::load(mt.at(mx, my)) : mrd::F4{};
            const mrd::F4 O = mrd::Traits<mrd::PxF>::load(rf[(size_t)y * d.w + x]);
            float k = use_alpha != 0 ? M.a : (0.2126f * M.r + 0.7152f * M.g + 0.0722f * M.b) * M.a;
            k = k < 0.f ? 0.f : (k > 1.f ? 1.f : k);
            mrd::F4 o;
            if (show != 0) {
                o = mrd::F4{O.r * k, O.g * k, O.b * k, O.a};
            } else {
                o = mrd::F4{S.r + (O.r - S.r) * k, S.g + (O.g - S.g) * k, S.b + (O.b - S.b) * k, S.a + (O.a - S.a) * k};
            }
            d.at(x, y) = mrd::Traits<P>::store(o);
        }
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    if (!ctx.src2) return aegl::RunReliefCpu(ctx, Decode(rec));
    using namespace fx_beauty_gen;
    const int use_alpha = (int)rec.v[kParam_MatteChannel] == 2 ? 1 : 0;
    const int show = rec.v[kParam_ShowSkinMask] != 0.0 ? 1 : 0;
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            BeautyWithMatte<mrd::Px8>(ctx, Decode(rec), use_alpha, show);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            BeautyWithMatte<mrd::Px16>(ctx, Decode(rec), use_alpha, show);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            BeautyWithMatte<mrd::PxF>(ctx, Decode(rec), use_alpha, show);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::ReliefArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_beauty_gen;
    mrd::ReliefArgs a;
    a.mode = 17;
    const float ds = 0.5f * (rec.dsx + rec.dsy);
    const float sig = std::max((float)rec.v[kParam_Smoothness], 0.f) * ds;  // render px
    a.r = (int)std::ceil(3.f * sig);
    a.wx = 2.f * sig;
    a.wy = 2.f * sig;
    a.range = std::max((float)(rec.v[kParam_DetailTolerance] / 100.0), 1e-3f);
    a.gx = 0.5f * rec.dsx;
    a.gy = 0.5f * rec.dsy;
    {
        const double r = rec.col[kParam_SkinColor][0], g = rec.col[kParam_SkinColor][1], b = rec.col[kParam_SkinColor][2];
        const double y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        a.skin_cb = (float)((b - y) / 1.8556);
        a.skin_cr = (float)((r - y) / 1.5748);
    }
    a.skin_range = (float)(rec.v[kParam_ChromaRange] / 100.0);
    a.lo[0] = (float)(rec.v[kParam_LumaMin] / 100.0);
    a.hi[0] = (float)(rec.v[kParam_LumaMax] / 100.0);
    a.amt_l = (float)(rec.v[kParam_Smoothing] / 100.0);
    a.bright = (float)(rec.v[kParam_Brightness] / 100.0);
    a.warmth = (float)(rec.v[kParam_Warmth] / 100.0);
    a.show_matte = rec.v[kParam_ShowSkinMask] != 0.0 ? 1 : 0;
    if (rec.v[kParam_SkinDetection] == 0.0) {
        // Everything is skin (the mask is the layer's alpha): the Matte alone decides.
        a.skin_range = 1e6f;
        a.lo[0] = -1e6f;
        a.hi[0] = 1e6f;
    }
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

}  // namespace fx_beauty
