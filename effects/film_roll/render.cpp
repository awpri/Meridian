// T8-75 MRD Film Roll — decode + pad + CPU render: the roll composed into a 32f plane
// (dst plus the damage's margin), then the film damage op 10 over it, stored once.
// Device mirror of the roll: MrdFilmRollComp (kernels/film_roll.kernel).
#include "render.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "aegl/gather_effect.h"
#include "aegl/mrd_views.h"
#include "effect_gen.h"
#include "mrd/convert.h"
#include "mrd/noise.h"
#include "mrd/transition.h"
#include "mrd/warp.h"

namespace fx_film_roll {
namespace {

float Smooth(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    return t * t * (3.f - 2.f * t);
}

float Progress(const aegl::Recipe& rec) {
    const float p = (float)rec.v[fx_film_roll_gen::kParam_Progress] / 100.f;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

float LayerH(const aegl::Recipe& rec) {
    float lh = (float)rec.ref_height * rec.dsy;
    if (lh < 1.f) lh = (float)(rec.in_rect.bottom - rec.in_rect.top);
    return std::max(lh, 1.f);
}

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const Roll r = DecodeRoll(rec);
    // The roll reads rows up to a frame (and a line) away; the damage adds its shake.
    *pad_x = r.margin + 2;
    *pad_y = (int)std::ceil(r.h + r.line) + r.margin + 2;
}

bool Clip(const aegl::Recipe&) { return true; }  // the roll stays in the layer frame
bool TimeVarying(const aegl::Recipe&) { return true; }

// The composed roll at plane (x, y) (plane (0,0) = dst (-m, -m)); layer coords of
// A's / B's (0,0) are (ax0, ay0) / (bx0, by0).
template <class P>
mrd::F4 RollPixel(const mrd::ConstView<P>& A, const mrd::ConstView<P>& B, bool hasB, const Roll& r, float lx,
                  float ly, float ax0, float ay0, float bx0, float by0) {
    if (ly < 0.f || ly >= r.h) return mrd::F4{};
    const float t = ly + r.offset;
    if (t < r.h) return mrd::WarpSample(A, lx - ax0, t - ay0, mrd::WarpEdge::Transparent);
    if (t < r.h + r.line) return mrd::F4{r.lc[0], r.lc[1], r.lc[2], 1.f};
    if (!hasB) return mrd::F4{};
    return mrd::WarpSample(B, lx - bx0, t - r.h - r.line - by0, mrd::WarpEdge::Transparent);
}

template <class P>
PF_Err RenderDepth(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::View<P> dst = aegl::DstView<P>(ctx.dst);
    const Roll r = DecodeRoll(rec);
    if (!r.on) {
        mrd::DissolveArgs dm;
        dm.mix = r.mix;
        dm.origin_ax = ctx.origin_x;
        dm.origin_ay = ctx.origin_y;
        dm.origin_bx = ctx.origin2_x;
        dm.origin_by = ctx.origin2_y;
        mrd::DissolveRender(aegl::SrcView<P>(ctx.src), ctx.src2 ? aegl::SrcView<P>(ctx.src2) : mrd::ConstView<P>{},
                            dst, dm);
        return PF_Err_NONE;
    }
    const mrd::ConstView<P> A = aegl::SrcView<P>(ctx.src);
    const mrd::ConstView<P> B = ctx.src2 ? aegl::SrcView<P>(ctx.src2) : mrd::ConstView<P>{};
    const float lx0 = (float)rec.out_rect.left, ly0 = (float)rec.out_rect.top;
    const float ax0 = lx0 - (float)ctx.origin_x, ay0 = ly0 - (float)ctx.origin_y;
    const float bx0 = lx0 - (float)ctx.origin2_x, by0 = ly0 - (float)ctx.origin2_y;
    const int m = r.margin, pw = dst.w + 2 * m, ph = dst.h + 2 * m;
    mrd::FloatPlane pl(pw, ph);
    for (int y = 0; y < ph; ++y)
        for (int x = 0; x < pw; ++x) {
            const float lx = lx0 + (float)(x - m) + 0.5f, ly = ly0 + (float)(y - m) + 0.5f;
            pl.px[(size_t)y * pw + x] =
                mrd::Traits<mrd::PxF>::store(RollPixel(A, B, ctx.src2 != nullptr, r, lx, ly, ax0, ay0, bx0, by0));
        }
    mrd::GatherArgs a = DecodeDamage(rec);
    a.origin_x = m;
    a.origin_y = m;
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) dst.at(x, y) = mrd::Traits<P>::store(mrd::GatherPixel(pl.cview(), a, x, y));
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

Roll DecodeRoll(const aegl::Recipe& rec) {
    using namespace fx_film_roll_gen;
    Roll r;
    const float p = Progress(rec);
    r.on = p > 0.f && p < 1.f;
    r.mix = p >= 1.f ? 1.f : 0.f;
    const float q = rec.v[kParam_Ease] != 0.0 ? Smooth(0.f, 1.f, p) : p;
    r.h = LayerH(rec);
    r.line = std::max((float)rec.v[kParam_FrameLine], 0.f) * rec.dsy;
    r.offset = q * (r.h + r.line);
    for (int c = 0; c < 3; ++c) r.lc[c] = rec.col[kParam_LineColor][c];
    const mrd::GatherArgs d = DecodeDamage(rec);
    r.margin = (int)std::ceil(std::max(std::fabs(d.p[0]), std::fabs(d.p[1]))) + 2;
    return r;
}

mrd::GatherArgs DecodeDamage(const aegl::Recipe& rec) {
    using namespace fx_film_roll_gen;
    const float p = Progress(rec);
    const float e = 1.f - std::fabs(2.f * p - 1.f);
    const float s = (float)(rec.v[kParam_Damage] / 100.0) * Smooth(0.f, 0.6f, e);  // damage strength now
    mrd::GatherArgs a;
    aegl::FillGatherPlacement(a, rec, false);
    a.op = 10;
    // Per-frame randomness: 240 Hz time buckets are distinct at 24..120 fps.
    const int32_t fkey = (int32_t)std::floor(rec.time_sec * 240.0 + 0.5);
    const uint32_t seed = (uint32_t)((int32_t)rec.v[kParam_Seed] * 9973);
    float lw = (float)rec.ref_width, lh = (float)rec.ref_height;  // full-res layer
    if (lw < 1.f || lh < 1.f) {
        lw = (float)(rec.in_rect.right - rec.in_rect.left) * a.inv_dsx;
        lh = (float)(rec.in_rect.bottom - rec.in_rect.top) * a.inv_dsy;
    }
    a.salt = seed + (uint32_t)fkey * 7919u;
    const float sh = (float)rec.v[kParam_Shake] * s;
    a.p[0] = (2.f * mrd::Hash01((uint32_t)fkey, seed, 0x68E31DA4u) - 1.f) * sh * rec.dsx;
    a.p[1] = (2.f * mrd::Hash01((uint32_t)fkey, seed, 0x2C1B3C6Du) - 1.f) * sh * rec.dsy;
    a.p[2] = 1.f + (2.f * mrd::Hash01((uint32_t)fkey, seed, 0x297A2D39u) - 1.f) * (float)(rec.v[kParam_Flicker] / 100.0) * s;
    a.i[0] = std::min(std::max((int)(rec.v[kParam_Scratches] + 0.5), 0), 8);
    a.p[3] = 0.6f * s;
    a.p[4] = 1.5f;
    a.p[5] = 1.f;
    for (int k = 0; k < 8; ++k) {
        const uint32_t uk = (uint32_t)k;
        const double tt = rec.time_sec * 0.3 + (double)k * 7.13;
        const double f0 = std::floor(tt), ft = tt - f0, fs = ft * ft * (3.0 - 2.0 * ft);
        const double w0 = mrd::Hash01((uint32_t)(int32_t)f0, uk, seed ^ 0x5851F42Du);
        const double w1 = mrd::Hash01((uint32_t)(int32_t)f0 + 1u, uk, seed ^ 0x5851F42Du);
        const double wander = (2.0 * (w0 + (w1 - w0) * fs) - 1.0) * 20.0;
        const bool shown = mrd::Hash01(uk, (uint32_t)fkey, seed ^ 0x3C6EF372u) < 0.7;
        a.p[6 + k] = shown ? (float)(mrd::Hash01(uk, seed, 0x1B873593u) * lw + wander) : -1e9f;
    }
    a.p[14] = (float)(rec.v[kParam_Dust] / 100.0) * s;
    a.p[15] = 1.5f;
    a.p[16] = 0.5f;
    a.p[17] = 0.5f;
    a.i[1] = 1;
    a.p[18] = 0.6f * s;
    a.p[19] = 1.f;
    a.p[24] = 40.f;
    a.p[20] = lw;
    a.p[21] = lh;
    a.p[22] = (float)(rec.v[kParam_Stains] / 100.0) * s;
    a.p[23] = 150.f;
    a.i[2] = (int)(seed + (uint32_t)(int32_t)std::floor(rec.time_sec * 0.5) * 2654435761u);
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
        Clip,         // the roll stays in the layer frame
        TimeVarying,  // time_varying
    };
    return h;
}

}  // namespace fx_film_roll
