// T8-30 MRD Through Blur — GPU dispatch: shared blur (H, V) per side, then
// the premultiplied exact-endpoint mix. Up to 5 dispatches / 4 scratch worlds
// (the B chain is skipped when the layer param is disconnected).
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"
#include "mrd_kernel_values.h"

namespace fx_through_blur {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

// Fill the H+V pass pair blurring `src` (placed at origin ox/oy relative to
// dst) through `inter` into `prime` (both dst-sized; inter has a vertical apron).
void FillBlurPair(mrd::MrdBlurPassValues* h, mrd::MrdBlurPassValues* v,
                  const PF_EffectWorld* src, const PF_EffectWorld* inter,
                  const PF_EffectWorld* prime, int ox, int oy,
                  const ThroughBlurSetup& s) {
    h->srcPitch = (int)(src->rowbytes / kBytesPerPixel);
    h->dstPitch = (int)(inter->rowbytes / kBytesPerPixel);
    h->in16f = 0;
    h->srcW = src->width;
    h->srcH = src->height;
    h->dstW = inter->width;
    h->dstH = inter->height;
    h->offX = ox;
    h->offY = oy - s.radius_y;
    h->horiz = 1;
    h->radius = s.radius_x;
    h->filter = (int)mrd::BlurFilter::Gauss;
    h->edge = (int)mrd::EdgeMode::HoldFrame;
    h->width = s.width_x;
    h->covOff = ox;
    h->covExtent = src->width;

    *v = *h;
    v->srcPitch = (int)(inter->rowbytes / kBytesPerPixel);
    v->dstPitch = (int)(prime->rowbytes / kBytesPerPixel);
    v->srcW = inter->width;
    v->srcH = inter->height;
    v->dstW = prime->width;
    v->dstH = prime->height;
    v->offX = 0;
    v->offY = s.radius_y;
    v->horiz = 0;
    v->radius = s.radius_y;
    v->width = s.width_y;
    v->covOff = oy;
    v->covExtent = src->height;
}

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdBlurPass", "MrdThroughMix"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const ThroughBlurSetup s = DecodeSetup(rec);
    const int ry = s.radius_y;
    const int dw = ctx.dst->width, dh = ctx.dst->height;

    PF_EffectWorld* interA = nullptr;
    PF_EffectWorld* aPrime = nullptr;
    PF_EffectWorld* interB = nullptr;
    PF_EffectWorld* bPrime = nullptr;
    PF_Err err = aegl::GpuCreateWorld(ctx, dw, dh + 2 * ry, &interA);
    if (!err) err = aegl::GpuCreateWorld(ctx, dw, dh, &aPrime);
    if (!err && ctx.src2) err = aegl::GpuCreateWorld(ctx, dw, dh + 2 * ry, &interB);
    if (!err && ctx.src2) err = aegl::GpuCreateWorld(ctx, dw, dh, &bPrime);

    if (!err) {
        mrd::MrdBlurPassValues ah, av, bh, bv;
        FillBlurPair(&ah, &av, ctx.src, interA, aPrime, ctx.origin_x, ctx.origin_y, s);

        mrd::MrdDissolveValues m;  // MrdThroughMix pins the same value order
        m.aPitch = (int)(aPrime->rowbytes / kBytesPerPixel);
        m.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
        m.in16f = 0;
        m.dstW = dw;
        m.dstH = dh;
        m.aW = dw;
        m.aH = dh;
        m.offAX = 0;
        m.offAY = 0;
        m.offBX = 0;
        m.offBY = 0;
        m.mix = s.mix;

        aegl::GpuDispatch d[5];
        int n = 0;
        d[n++] = {"MrdBlurPass", (unsigned)interA->width, (unsigned)interA->height,
                  {ctx.src, interA, nullptr, nullptr}, 2, &ah, sizeof(ah)};
        d[n++] = {"MrdBlurPass", (unsigned)dw, (unsigned)dh,
                  {interA, aPrime, nullptr, nullptr}, 2, &av, sizeof(av)};
        const PF_EffectWorld* bSide = aPrime;  // placeholder when disconnected
        if (ctx.src2) {
            FillBlurPair(&bh, &bv, ctx.src2, interB, bPrime, ctx.origin2_x, ctx.origin2_y,
                         s);
            d[n++] = {"MrdBlurPass", (unsigned)interB->width, (unsigned)interB->height,
                      {ctx.src2, interB, nullptr, nullptr}, 2, &bh, sizeof(bh)};
            d[n++] = {"MrdBlurPass", (unsigned)dw, (unsigned)dh,
                      {interB, bPrime, nullptr, nullptr}, 2, &bv, sizeof(bv)};
            bSide = bPrime;
        }
        m.bPitch = (int)(bSide->rowbytes / kBytesPerPixel);
        m.bW = dw;
        m.bH = dh;
        m.hasB = ctx.src2 ? 1 : 0;
        d[n++] = {"MrdThroughMix", (unsigned)dw, (unsigned)dh,
                  {aPrime, bSide, ctx.dst, nullptr}, 3, &m, sizeof(m)};
        err = aegl::GpuRun(ctx, d, n);
    }

    PF_EffectWorld* scratch[4] = {bPrime, interB, aPrime, interA};
    for (int i = 0; i < 4; ++i) {
        if (scratch[i]) {
            const PF_Err err2 = aegl::GpuDisposeWorld(ctx, scratch[i]);
            if (!err) err = err2;
        }
    }
    return err;
}

}  // namespace fx_through_blur
