// Generic dissolve-through-X: any engine X runs on A and on B at the envelope
// strength into dst-sized 32f intermediates, then the premultiplied
// exact-endpoint mix (mrd::DissolveRender / MrdThroughMix in
// core/kernels/mrd_through_mix.h). The exact 0% and 100% frames (envelope 0,
// `effect_on` false) take the plain dissolve straight from the inputs, so the
// endpoints are bit-exact copies of A and B.
//
// CPU: the engine's own Run*Cpu is called on a sub-context whose src/dst are
// 32f worlds wrapping float buffers — 8/16-bit inputs are processed at 32f and
// quantized once at the end (the mrd/convert.h multi-stage rule). GPU: the
// engine's Run*Gpu is called per side with dst = a scratch world, then one
// MrdThroughMix dispatch. Pad = the engine's pad at the current strength.
#pragma once

#include <vector>

#include "aegl/aegl.h"
#include "aegl/mrd_views.h"
#include "mrd/convert.h"
#include "mrd/transition.h"
#include "mrd_kernel_values.h"

namespace aegl {

// A PF_EffectWorld view of a 32f buffer (CPU engines read data/rowbytes/w/h).
inline PF_EffectWorld FloatWorld(mrd::PxF* px, int w, int h) {
    PF_EffectWorld wd{};
    wd.data = reinterpret_cast<PF_PixelPtr>(px);
    wd.width = w;
    wd.height = h;
    wd.rowbytes = (A_long)(w * sizeof(PF_PixelFloat));
    return wd;
}

template <class P, class RunFn>
PF_Err ThroughCpuDepth(const CpuCtx& ctx, float mix, bool effect_on, RunFn& run) {
    const mrd::View<P> dst = DstView<P>(ctx.dst);
    mrd::DissolveArgs dm;
    dm.mix = mix;
    if (!effect_on) {
        dm.origin_ax = ctx.origin_x;
        dm.origin_ay = ctx.origin_y;
        dm.origin_bx = ctx.origin2_x;
        dm.origin_by = ctx.origin2_y;
        mrd::DissolveRender(SrcView<P>(ctx.src),
                            ctx.src2 ? SrcView<P>(ctx.src2) : mrd::ConstView<P>{}, dst, dm);
        return PF_Err_NONE;
    }
    auto side = [&](PF_EffectWorld* in, int ox, int oy, mrd::FloatPlane& out) -> PF_Err {
        std::vector<mrd::PxF> f = mrd::ToFloat(SrcView<P>(in));
        PF_EffectWorld fin = FloatWorld(f.data(), in->width, in->height);
        PF_EffectWorld fout = FloatWorld(out.px.data(), out.w, out.h);
        CpuCtx sub = ctx;
        sub.src = &fin;
        sub.dst = &fout;
        sub.format = PF_PixelFormat_ARGB128;
        sub.origin_x = ox;
        sub.origin_y = oy;
        sub.src2 = nullptr;
        return run(sub);
    };
    mrd::FloatPlane ap(dst.w, dst.h), mixed(dst.w, dst.h);
    PF_Err err = side(ctx.src, ctx.origin_x, ctx.origin_y, ap);
    if (err) return err;
    if (ctx.src2) {
        mrd::FloatPlane bp(dst.w, dst.h);
        err = side(ctx.src2, ctx.origin2_x, ctx.origin2_y, bp);
        if (err) return err;
        mrd::DissolveRender(ap.cview(), bp.cview(), mixed.view(), dm);
    } else {
        mrd::DissolveRender(ap.cview(), mrd::ConstView<mrd::PxF>{}, mixed.view(), dm);
    }
    mrd::StoreFromFloat(mixed.cview(), dst);
    return PF_Err_NONE;
}

// run(const CpuCtx& sub) -> PF_Err renders the engine for one side.
template <class RunFn>
PF_Err RunThroughCpu(const CpuCtx& ctx, float mix, bool effect_on, RunFn run) {
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return ThroughCpuDepth<mrd::Px8>(ctx, mix, effect_on, run);
        case PF_PixelFormat_ARGB64:
            return ThroughCpuDepth<mrd::Px16>(ctx, mix, effect_on, run);
        case PF_PixelFormat_ARGB128:
            return ThroughCpuDepth<mrd::PxF>(ctx, mix, effect_on, run);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

// run(const GpuCtx& sub) -> PF_Err renders the engine for one side into sub.dst.
template <class RunFn>
PF_Err RunThroughGpu(const GpuCtx& ctx, float mix, bool effect_on, RunFn run) {
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const int dw = ctx.dst->width, dh = ctx.dst->height;
    mrd::MrdDissolveValues m;  // MrdThroughMix pins the same value order
    m.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    m.in16f = 0;
    m.dstW = dw;
    m.dstH = dh;
    m.mix = mix;
    m.hasB = ctx.src2 ? 1 : 0;
    if (!effect_on) {
        const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;
        m.aPitch = (int)(ctx.src->rowbytes / kBpp);
        m.bPitch = (int)(b->rowbytes / kBpp);
        m.aW = ctx.src->width;
        m.aH = ctx.src->height;
        m.bW = b->width;
        m.bH = b->height;
        m.offAX = ctx.origin_x;
        m.offAY = ctx.origin_y;
        m.offBX = ctx.origin2_x;
        m.offBY = ctx.origin2_y;
        GpuDispatch d[1];
        d[0] = {"MrdThroughMix", (unsigned)dw, (unsigned)dh, {ctx.src, b, ctx.dst, nullptr}, 3,
                &m, sizeof(m)};
        return GpuRun(ctx, d, 1);
    }
    PF_EffectWorld *ap = nullptr, *bp = nullptr;
    PF_Err err = GpuCreateWorld(ctx, dw, dh, &ap);
    if (!err && ctx.src2) err = GpuCreateWorld(ctx, dw, dh, &bp);
    if (!err) {
        GpuCtx sa = ctx;
        sa.dst = ap;
        sa.src2 = nullptr;
        err = run(sa);
    }
    if (!err && bp) {
        GpuCtx sb = ctx;
        sb.src = ctx.src2;
        sb.origin_x = ctx.origin2_x;
        sb.origin_y = ctx.origin2_y;
        sb.dst = bp;
        sb.src2 = nullptr;
        err = run(sb);
    }
    if (!err) {
        const PF_EffectWorld* bSide = bp ? bp : ap;  // placeholder when disconnected
        m.aPitch = (int)(ap->rowbytes / kBpp);
        m.bPitch = (int)(bSide->rowbytes / kBpp);
        m.aW = dw;
        m.aH = dh;
        m.bW = dw;
        m.bH = dh;
        m.offAX = 0;
        m.offAY = 0;
        m.offBX = 0;
        m.offBY = 0;
        GpuDispatch d[1];
        d[0] = {"MrdThroughMix", (unsigned)dw, (unsigned)dh, {ap, bSide, ctx.dst, nullptr}, 3,
                &m, sizeof(m)};
        err = GpuRun(ctx, d, 1);
    }
    PF_Err e2 = PF_Err_NONE;
    PF_EffectWorld* const made[2] = {bp, ap};
    for (PF_EffectWorld* w : made) {
        if (!w) continue;
        const PF_Err de = GpuDisposeWorld(ctx, w);
        if (!e2) e2 = de;
    }
    return err ? err : e2;
}

}  // namespace aegl
