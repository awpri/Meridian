// T8-76 MRD Film Dissolve — decode + CPU render (a point op over the two layers).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_film_dissolve {
namespace {

float Progress(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_film_dissolve_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

template <class P>
void Render(const aegl::CpuCtx& ctx, float t, float g) {
    const mrd::ConstView<P> a = aegl::SrcView<P>(ctx.src);
    const mrd::ConstView<P> b = ctx.src2 ? aegl::SrcView<P>(ctx.src2) : mrd::ConstView<P>{};
    const mrd::View<P> d = aegl::DstView<P>(ctx.dst);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            const int ax = x + ctx.origin_x, ay = y + ctx.origin_y;
            const int bx = x + ctx.origin2_x, by = y + ctx.origin2_y;
            const mrd::F4 A = (ax >= 0 && ay >= 0 && ax < a.w && ay < a.h) ? mrd::Traits<P>::load(a.at(ax, ay)) : mrd::F4{};
            const mrd::F4 B = (bx >= 0 && by >= 0 && bx < b.w && by < b.h) ? mrd::Traits<P>::load(b.at(bx, by)) : mrd::F4{};
            d.at(x, y) = mrd::Traits<P>::store(FilmDissolvePixel(A, B, t, g));
        }
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const float t = Progress(rec);
    const float g = (float)std::max(rec.v[fx_film_dissolve_gen::kParam_Gamma], 1.0);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            Render<mrd::Px8>(ctx, t, g);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            Render<mrd::Px16>(ctx, t, g);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            Render<mrd::PxF>(ctx, t, g);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::F4 FilmDissolvePixel(const mrd::F4& A, const mrd::F4& B, float t, float g) {
    if (t <= 0.f) return A;
    if (t >= 1.f) return B;
    const float s = 1.f - t;
    const float wa = s * A.a, wb = t * B.a;
    const float oa = wa + wb;
    if (oa <= 1e-9f) return mrd::F4{};
    const float ig = 1.f / g, inv = 1.f / oa;
    const float r = (std::pow(A.r > 0.f ? A.r : 0.f, g) * wa + std::pow(B.r > 0.f ? B.r : 0.f, g) * wb) * inv;
    const float gg = (std::pow(A.g > 0.f ? A.g : 0.f, g) * wa + std::pow(B.g > 0.f ? B.g : 0.f, g) * wb) * inv;
    const float b = (std::pow(A.b > 0.f ? A.b : 0.f, g) * wa + std::pow(B.b > 0.f ? B.b : 0.f, g) * wb) * inv;
    return mrd::F4{std::pow(r, ig), std::pow(gg, ig), std::pow(b, ig), oa};
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // either side may be visible anywhere it has pixels
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_film_dissolve
