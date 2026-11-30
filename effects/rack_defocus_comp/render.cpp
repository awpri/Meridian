// T1-19 MRD Rack Defocus Comp — decode + pad + CPU render: each layer through the Rack
// Defocus gather (op 7) at its own radius into a 32f plane, then foreground over middle
// over background (premultiplied) and one store.
#include "render.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "aegl/gather_effect.h"
#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/convert.h"

namespace fx_rack_defocus_comp {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    int r = 0;
    for (int k = 0; k < 3; ++k) r = std::max(r, Decode(rec, k).i[0]);
    *pad_x = r + 1;
    *pad_y = r + 1;
}

// A PF_EffectWorld view of a 32f buffer (the gather reads data / rowbytes / w / h).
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
    PF_EffectWorld* in[3] = {ctx.src, ctx.aux[0], ctx.src2};
    const int ox[3] = {ctx.origin_x, ctx.aux_origin_x[0], ctx.origin2_x};
    const int oy[3] = {ctx.origin_y, ctx.aux_origin_y[0], ctx.origin2_y};
    std::vector<mrd::FloatPlane> pl;
    pl.reserve(3);
    for (int k = 0; k < 3; ++k) {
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
        sub.src2 = nullptr;
        const PF_Err err = aegl::RunGatherCpu(sub, Decode(rec, k));
        if (err) return err;
    }
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            float r = 0.f, g = 0.f, b = 0.f, a = 0.f;
            for (int k = 0; k < 3; ++k) {  // back to front: each layer over the stack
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

mrd::GatherArgs Decode(const aegl::Recipe& rec, int which) {
    using namespace fx_rack_defocus_comp_gen;
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);  // layers keep their transparent edges
    a.op = 7;
    const int kr[3] = {kParam_BackgroundDefocus, kParam_MiddleDefocus, kParam_ForegroundDefocus};
    const float sc = aegl::GatherScale(rec);
    const float cap = (float)(mrd::kGatherMaxDefocusRadius - 1);
    const float r = std::min(std::max((float)rec.v[kr[which < 0 ? 0 : (which > 2 ? 2 : which)]] * sc, 0.f), cap);
    for (int c = 0; c < 4; ++c) a.p[c] = r;
    a.i[0] = std::min((int)std::ceil(r) + 1, mrd::kGatherMaxDefocusRadius);
    const int pts = (int)std::floor(rec.v[kParam_IrisPoints] + 0.5);
    a.i[1] = pts < 3 ? 0 : std::min(pts, 12);
    a.p[6] = rec.v[kParam_UseGamma] != 0.0 ? (float)std::max(rec.v[kParam_Gamma], 0.1) : 1.f;
    // Frame center / half-diagonal (render px) for the cat's-eye clip.
    float lw = (float)rec.ref_width * rec.dsx, lh = (float)rec.ref_height * rec.dsy;
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left);
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    }
    a.p[12] = lw * 0.5f;
    a.p[13] = lh * 0.5f;
    a.p[14] = 2.f / std::max(std::sqrt(lw * lw + lh * lh), 1.f);
    a.p[4] = (float)(rec.v[kParam_IrisRotation] * 0.017453292519943295);
    a.p[5] = (float)(rec.v[kParam_Roundness] / 100.0);
    a.p[7] = (float)std::pow(rec.v[kParam_HighlightThreshold] / 100.0, (double)a.p[6]);
    a.p[8] = (float)(rec.v[kParam_HighlightBoost] / 100.0);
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
        nullptr,  // defocus spreads past the layers
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_rack_defocus_comp
