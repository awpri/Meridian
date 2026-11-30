// T0-10 MRD Drop Shadow — GPU dispatch: matte -> shared blur (H, V) with the
// shadow offset folded into the pass origins -> composite under the source.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd/blur.h"
#include "mrd_kernel_values.h"

namespace fx_drop_shadow {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdShadowMatte", "MrdBlurPass", "MrdShadowComp"};
const int kMetalKernelCount = 3;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    ShadowSetup s = DecodeSetup(rec);
    const int ry = s.radius_y;

    PF_EffectWorld* matte = nullptr;   // alpha matte, src-sized
    PF_EffectWorld* inter = nullptr;   // H-blurred, dst + vertical apron
    PF_EffectWorld* shadow = nullptr;  // blurred + offset shadow, dst-sized
    PF_Err err = aegl::GpuCreateWorld(ctx, ctx.src->width, ctx.src->height, &matte);
    if (!err) err = aegl::GpuCreateWorld(ctx, ctx.dst->width, ctx.dst->height + 2 * ry, &inter);
    if (!err) err = aegl::GpuCreateWorld(ctx, ctx.dst->width, ctx.dst->height, &shadow);

    if (!err) {
        mrd::MrdShadowMatteValues m;
        m.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
        m.dstPitch = (int)(matte->rowbytes / kBytesPerPixel);
        m.in16f = 0;
        m.w = ctx.src->width;
        m.h = ctx.src->height;

        // Shadow offset folds into the blur origins (mirrors the CPU path).
        const int box = ctx.origin_x - s.args.offset_x;
        const int boy = ctx.origin_y - s.args.offset_y;

        mrd::MrdBlurPassValues h;
        h.srcPitch = (int)(matte->rowbytes / kBytesPerPixel);
        h.dstPitch = (int)(inter->rowbytes / kBytesPerPixel);
        h.in16f = 0;
        h.srcW = matte->width;
        h.srcH = matte->height;
        h.dstW = inter->width;
        h.dstH = inter->height;
        h.offX = box;
        h.offY = boy - ry;
        h.horiz = 1;
        h.radius = s.radius_x;
        h.filter = (int)mrd::BlurFilter::Gauss;
        h.edge = (int)mrd::EdgeMode::Transparent;
        h.width = s.args.softness_x;
        h.covOff = box;
        h.covExtent = matte->width;

        mrd::MrdBlurPassValues v = h;
        v.srcPitch = (int)(inter->rowbytes / kBytesPerPixel);
        v.dstPitch = (int)(shadow->rowbytes / kBytesPerPixel);
        v.srcW = inter->width;
        v.srcH = inter->height;
        v.dstW = shadow->width;
        v.dstH = shadow->height;
        v.offX = 0;
        v.offY = ry;
        v.horiz = 0;
        v.radius = ry;
        v.width = s.args.softness_y;
        v.covOff = boy;
        v.covExtent = matte->height;

        mrd::MrdShadowCompValues c;
        c.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
        c.shadowPitch = (int)(shadow->rowbytes / kBytesPerPixel);
        c.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
        c.in16f = 0;
        c.dstW = ctx.dst->width;
        c.dstH = ctx.dst->height;
        c.offX = ctx.origin_x;
        c.offY = ctx.origin_y;
        c.srcW = ctx.src->width;
        c.srcH = ctx.src->height;
        c.opacity = s.args.opacity;
        c.shadowOnly = s.args.shadow_only ? 1 : 0;

        aegl::GpuDispatch d[4];
        d[0] = {"MrdShadowMatte", (unsigned)matte->width, (unsigned)matte->height,
                {ctx.src, matte, nullptr, nullptr}, 2, &m, sizeof(m)};
        d[1] = {"MrdBlurPass", (unsigned)inter->width, (unsigned)inter->height,
                {matte, inter, nullptr, nullptr}, 2, &h, sizeof(h)};
        d[2] = {"MrdBlurPass", (unsigned)shadow->width, (unsigned)shadow->height,
                {inter, shadow, nullptr, nullptr}, 2, &v, sizeof(v)};
        d[3] = {"MrdShadowComp", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
                {ctx.src, shadow, ctx.dst, nullptr}, 3, &c, sizeof(c)};
        err = aegl::GpuRun(ctx, d, 4);
    }

    PF_EffectWorld* scratch[3] = {shadow, inter, matte};
    for (int i = 0; i < 3; ++i) {
        if (scratch[i]) {
            const PF_Err err2 = aegl::GpuDisposeWorld(ctx, scratch[i]);
            if (!err) err = err2;
        }
    }
    return err;
}

}  // namespace fx_drop_shadow
