// T8-40 MRD Through Glow — GPU dispatch: the full glow chain (extract ->
// blur H/V -> composite) per side at envelope intensity, then the
// premultiplied exact-endpoint mix. Up to 9 dispatches / 8 scratch worlds;
// intensity 0 (the exact 0%/100% frames) collapses to a single mix dispatch.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"
#include "mrd_kernel_values.h"

namespace fx_through_glow {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

struct GlowChain {
    PF_EffectWorld* hi = nullptr;
    PF_EffectWorld* inter = nullptr;
    PF_EffectWorld* glow = nullptr;
    PF_EffectWorld* prime = nullptr;
    mrd::MrdGlowExtractValues e;
    mrd::MrdBlurPassValues h, v;
    mrd::MrdGlowCompValues c;
};

PF_Err CreateChain(const aegl::GpuCtx& ctx, const PF_EffectWorld* src, int dw, int dh,
                   int ry, GlowChain* g) {
    PF_Err err = aegl::GpuCreateWorld(ctx, src->width, src->height, &g->hi);
    if (!err) err = aegl::GpuCreateWorld(ctx, dw, dh + 2 * ry, &g->inter);
    if (!err) err = aegl::GpuCreateWorld(ctx, dw, dh, &g->glow);
    if (!err) err = aegl::GpuCreateWorld(ctx, dw, dh, &g->prime);
    return err;
}

void FillChain(GlowChain* g, const PF_EffectWorld* src, int ox, int oy,
               const ThroughGlowSetup& s) {
    g->e.srcPitch = (int)(src->rowbytes / kBytesPerPixel);
    g->e.dstPitch = (int)(g->hi->rowbytes / kBytesPerPixel);
    g->e.in16f = 0;
    g->e.w = src->width;
    g->e.h = src->height;
    g->e.threshold = s.args.threshold;

    g->h.srcPitch = (int)(g->hi->rowbytes / kBytesPerPixel);
    g->h.dstPitch = (int)(g->inter->rowbytes / kBytesPerPixel);
    g->h.in16f = 0;
    g->h.srcW = g->hi->width;
    g->h.srcH = g->hi->height;
    g->h.dstW = g->inter->width;
    g->h.dstH = g->inter->height;
    g->h.offX = ox;
    g->h.offY = oy - s.radius_y;
    g->h.horiz = 1;
    g->h.radius = s.radius_x;
    g->h.filter = (int)mrd::BlurFilter::Gauss;
    g->h.edge = (int)mrd::EdgeMode::Transparent;  // glow fades naturally
    g->h.width = s.args.width_x;
    g->h.covOff = ox;
    g->h.covExtent = g->hi->width;

    g->v = g->h;
    g->v.srcPitch = (int)(g->inter->rowbytes / kBytesPerPixel);
    g->v.dstPitch = (int)(g->glow->rowbytes / kBytesPerPixel);
    g->v.srcW = g->inter->width;
    g->v.srcH = g->inter->height;
    g->v.dstW = g->glow->width;
    g->v.dstH = g->glow->height;
    g->v.offX = 0;
    g->v.offY = s.radius_y;
    g->v.horiz = 0;
    g->v.radius = s.radius_y;
    g->v.width = s.args.width_y;
    g->v.covOff = oy;
    g->v.covExtent = g->hi->height;

    g->c.srcPitch = (int)(src->rowbytes / kBytesPerPixel);
    g->c.glowPitch = (int)(g->glow->rowbytes / kBytesPerPixel);
    g->c.dstPitch = (int)(g->prime->rowbytes / kBytesPerPixel);
    g->c.in16f = 0;
    g->c.dstW = g->prime->width;
    g->c.dstH = g->prime->height;
    g->c.offX = ox;
    g->c.offY = oy;
    g->c.srcW = src->width;
    g->c.srcH = src->height;
    g->c.intensity = s.args.intensity;
    g->c.mode = (int)s.args.mode;
}

int PushChain(aegl::GpuDispatch* d, int n, const PF_EffectWorld* src, GlowChain* g) {
    d[n++] = {"MrdGlowExtract", (unsigned)g->hi->width, (unsigned)g->hi->height,
              {src, g->hi, nullptr, nullptr}, 2, &g->e, sizeof(g->e)};
    d[n++] = {"MrdBlurPass", (unsigned)g->inter->width, (unsigned)g->inter->height,
              {g->hi, g->inter, nullptr, nullptr}, 2, &g->h, sizeof(g->h)};
    d[n++] = {"MrdBlurPass", (unsigned)g->glow->width, (unsigned)g->glow->height,
              {g->inter, g->glow, nullptr, nullptr}, 2, &g->v, sizeof(g->v)};
    d[n++] = {"MrdGlowComp", (unsigned)g->prime->width, (unsigned)g->prime->height,
              {src, g->glow, g->prime, nullptr}, 3, &g->c, sizeof(g->c)};
    return n;
}

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGlowExtract", "MrdBlurPass", "MrdGlowComp",
                                         "MrdThroughMix"};
const int kMetalKernelCount = 4;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const ThroughGlowSetup s = DecodeSetup(rec);
    const int dw = ctx.dst->width, dh = ctx.dst->height;

    mrd::MrdDissolveValues m;  // MrdThroughMix pins the same value order
    m.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
    m.in16f = 0;
    m.dstW = dw;
    m.dstH = dh;
    m.mix = s.mix;
    m.hasB = ctx.src2 ? 1 : 0;

    if (s.args.intensity <= 0.f) {
        // Exact 0%/100% frames: plain dissolve straight from the inputs.
        const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;
        m.aPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
        m.bPitch = (int)(b->rowbytes / kBytesPerPixel);
        m.aW = ctx.src->width;
        m.aH = ctx.src->height;
        m.bW = b->width;
        m.bH = b->height;
        m.offAX = ctx.origin_x;
        m.offAY = ctx.origin_y;
        m.offBX = ctx.origin2_x;
        m.offBY = ctx.origin2_y;
        aegl::GpuDispatch d[1];
        d[0] = {"MrdThroughMix", (unsigned)dw, (unsigned)dh, {ctx.src, b, ctx.dst, nullptr},
                3, &m, sizeof(m)};
        return aegl::GpuRun(ctx, d, 1);
    }

    GlowChain a, b;
    PF_Err err = CreateChain(ctx, ctx.src, dw, dh, s.radius_y, &a);
    if (!err && ctx.src2) err = CreateChain(ctx, ctx.src2, dw, dh, s.radius_y, &b);

    if (!err) {
        FillChain(&a, ctx.src, ctx.origin_x, ctx.origin_y, s);
        aegl::GpuDispatch d[9];
        int n = PushChain(d, 0, ctx.src, &a);
        const PF_EffectWorld* bSide = a.prime;  // placeholder when disconnected
        if (ctx.src2) {
            FillChain(&b, ctx.src2, ctx.origin2_x, ctx.origin2_y, s);
            n = PushChain(d, n, ctx.src2, &b);
            bSide = b.prime;
        }
        m.aPitch = (int)(a.prime->rowbytes / kBytesPerPixel);
        m.bPitch = (int)(bSide->rowbytes / kBytesPerPixel);
        m.aW = dw;
        m.aH = dh;
        m.bW = dw;
        m.bH = dh;
        m.offAX = 0;
        m.offAY = 0;
        m.offBX = 0;
        m.offBY = 0;
        d[n++] = {"MrdThroughMix", (unsigned)dw, (unsigned)dh,
                  {a.prime, bSide, ctx.dst, nullptr}, 3, &m, sizeof(m)};
        err = aegl::GpuRun(ctx, d, n);
    }

    PF_EffectWorld* scratch[8] = {b.prime, b.glow, b.inter, b.hi,
                                  a.prime, a.glow, a.inter, a.hi};
    for (int i = 0; i < 8; ++i) {
        if (scratch[i]) {
            const PF_Err err2 = aegl::GpuDisposeWorld(ctx, scratch[i]);
            if (!err) err = err2;
        }
    }
    return err;
}

}  // namespace fx_through_glow
