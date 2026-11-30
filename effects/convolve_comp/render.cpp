// T1-24 MRD Convolve Comp — decode + pad + CPU render: each layer through the kernel-layer
// convolution at its own size into a 32f plane, then the foreground over the
// background (premultiplied, its alpha the matte) and one store.
#include "render.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "aegl/convolve_effect.h"
#include "aegl/mrd_views.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"
#include "mrd/convert.h"

namespace fx_convolve_comp {
namespace {

// Global: the kernel layer is mapped whole onto the kernel grid.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

// A PF_EffectWorld view of a 32f buffer (the convolution reads data / rowbytes / w / h).
PF_EffectWorld FloatWorld(mrd::PxF* px, int w, int h) {
    PF_EffectWorld wd{};
    wd.data = reinterpret_cast<PF_PixelPtr>(px);
    wd.width = w;
    wd.height = h;
    wd.rowbytes = (A_long)(w * sizeof(PF_PixelFloat));
    return wd;
}

template <class P>
PF_Err RenderDepth(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::View<P> dst = aegl::DstView<P>(ctx.dst);
    PF_EffectWorld* in[2] = {ctx.src, ctx.src2};  // background, foreground
    const int ox[2] = {ctx.origin_x, ctx.origin2_x};
    const int oy[2] = {ctx.origin_y, ctx.origin2_y};
    std::vector<mrd::PxF> kf;
    PF_EffectWorld kw{};
    if (ctx.aux[0]) {
        kf = mrd::ToFloat(aegl::SrcView<P>(ctx.aux[0]));
        kw = FloatWorld(kf.data(), ctx.aux[0]->width, ctx.aux[0]->height);
    }
    std::vector<mrd::FloatPlane> pl;
    pl.reserve(2);
    for (int k = 0; k < 2; ++k) {
        pl.emplace_back(dst.w, dst.h);
        if (!in[k]) continue;  // a disconnected layer stays transparent
        std::vector<mrd::PxF> f = mrd::ToFloat(aegl::SrcView<P>(in[k]));
        PF_EffectWorld fin = FloatWorld(f.data(), in[k]->width, in[k]->height);
        PF_EffectWorld fout = FloatWorld(pl[k].px.data(), dst.w, dst.h);
        aegl::CpuCtx sub = ctx;
        sub.src = &fin;
        sub.dst = &fout;
        sub.format = PF_PixelFormat_ARGB128;
        sub.origin_x = ox[k];
        sub.origin_y = oy[k];
        sub.src2 = ctx.aux[0] ? &kw : nullptr;
        const PF_Err err = aegl::RunConvolveCpu(sub, Decode(rec, k));
        if (err) return err;
    }
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            float r = 0.f, g = 0.f, b = 0.f, a = 0.f;
            for (int k = 0; k < 2; ++k) {  // back to front
                const mrd::F4 c = mrd::Traits<mrd::PxF>::load(pl[k].px[(size_t)y * dst.w + x]);
                const float t = 1.f - c.a;
                r = c.r * c.a + r * t;
                g = c.g * c.a + g * t;
                b = c.b * c.a + b * t;
                a = c.a + a * t;
            }
            const float inv = a > 1e-6f ? 1.f / a : 0.f;
            dst.at(x, y) = mrd::Traits<P>::store(mrd::F4{r * inv, g * inv, b * inv, a});
        }
    return PF_Err_NONE;
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return RenderDepth<mrd::Px8>(ctx, rec);
        case PF_PixelFormat_ARGB64:
            return RenderDepth<mrd::Px16>(ctx, rec);
        case PF_PixelFormat_ARGB128:
            return RenderDepth<mrd::PxF>(ctx, rec);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::ConvolveArgs Decode(const aegl::Recipe& rec, int which) {
    using namespace fx_convolve_comp_gen;
    mrd::ConvolveArgs a;
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    const double size = which == 0 ? rec.v[kParam_BackgroundSize] : rec.v[kParam_ForegroundSize];
    a.r = std::min(std::max((int)std::lround(0.5 * (size * ds - 1.0)), 0), mrd::kConvolveMaxRadius);
    a.kind = std::min(std::max((int)rec.v[kParam_KernelFrom] - 1, 0), 2);
    a.invert = rec.v[kParam_InvertKernel] != 0.0 ? 1 : 0;
    a.gamma = std::max((float)(rec.v[kParam_Highlights] / 100.0), 1.f);
    a.gain = (float)(rec.v[kParam_Brightness] / 100.0);
    a.mix = 1.f;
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
        nullptr,  // the layers and the kernel may be any size
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_convolve_comp
