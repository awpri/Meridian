// T0-03 MRD Glow — GPU dispatch: extract -> shared blur (H, V) -> composite.
// Four dispatches, three intermediates-worth of traffic; mirrors mrd::GlowRender.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd/blur.h"
#include "mrd_kernel_values.h"

namespace fx_glow {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGlowExtract", "MrdBlurPass", "MrdGlowComp"};
const int kMetalKernelCount = 3;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    GlowSetup s = DecodeSetup(rec);
    const int ry = s.radius_y;

    PF_EffectWorld* hi = nullptr;     // highlights, src-sized
    PF_EffectWorld* inter = nullptr;  // H-blurred, dst + vertical apron
    PF_EffectWorld* glow = nullptr;   // fully blurred, dst-sized
    PF_Err err = aegl::GpuCreateWorld(ctx, ctx.src->width, ctx.src->height, &hi);
    if (!err) err = aegl::GpuCreateWorld(ctx, ctx.dst->width, ctx.dst->height + 2 * ry, &inter);
    if (!err) err = aegl::GpuCreateWorld(ctx, ctx.dst->width, ctx.dst->height, &glow);

    if (!err) {
        mrd::MrdGlowExtractValues e;
        e.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
        e.dstPitch = (int)(hi->rowbytes / kBytesPerPixel);
        e.in16f = 0;
        e.w = ctx.src->width;
        e.h = ctx.src->height;
        e.threshold = s.args.threshold;

        mrd::MrdBlurPassValues h;
        h.srcPitch = (int)(hi->rowbytes / kBytesPerPixel);
        h.dstPitch = (int)(inter->rowbytes / kBytesPerPixel);
        h.in16f = 0;
        h.srcW = hi->width;
        h.srcH = hi->height;
        h.dstW = inter->width;
        h.dstH = inter->height;
        h.offX = ctx.origin_x;
        h.offY = ctx.origin_y - ry;
        h.horiz = 1;
        h.radius = s.radius_x;
        h.filter = (int)mrd::BlurFilter::Gauss;
        h.edge = (int)mrd::EdgeMode::Transparent;
        h.width = s.args.width_x;
        h.covOff = ctx.origin_x;
        h.covExtent = hi->width;

        mrd::MrdBlurPassValues v = h;
        v.srcPitch = (int)(inter->rowbytes / kBytesPerPixel);
        v.dstPitch = (int)(glow->rowbytes / kBytesPerPixel);
        v.srcW = inter->width;
        v.srcH = inter->height;
        v.dstW = glow->width;
        v.dstH = glow->height;
        v.offX = 0;
        v.offY = ry;
        v.horiz = 0;
        v.radius = ry;
        v.width = s.args.width_y;
        v.covOff = ctx.origin_y;
        v.covExtent = hi->height;

        mrd::MrdGlowCompValues c;
        c.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
        c.glowPitch = (int)(glow->rowbytes / kBytesPerPixel);
        c.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
        c.in16f = 0;
        c.dstW = ctx.dst->width;
        c.dstH = ctx.dst->height;
        c.offX = ctx.origin_x;
        c.offY = ctx.origin_y;
        c.srcW = ctx.src->width;
        c.srcH = ctx.src->height;
        c.intensity = s.args.intensity;
        c.mode = (int)s.args.mode;

        aegl::GpuDispatch d[4];
        d[0] = {"MrdGlowExtract", (unsigned)hi->width, (unsigned)hi->height,
                {ctx.src, hi, nullptr, nullptr}, 2, &e, sizeof(e)};
        d[1] = {"MrdBlurPass", (unsigned)inter->width, (unsigned)inter->height,
                {hi, inter, nullptr, nullptr}, 2, &h, sizeof(h)};
        d[2] = {"MrdBlurPass", (unsigned)glow->width, (unsigned)glow->height,
                {inter, glow, nullptr, nullptr}, 2, &v, sizeof(v)};
        d[3] = {"MrdGlowComp", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
                {ctx.src, glow, ctx.dst, nullptr}, 3, &c, sizeof(c)};
        err = aegl::GpuRun(ctx, d, 4);
    }

    PF_EffectWorld* scratch[3] = {glow, inter, hi};
    for (int i = 0; i < 3; ++i) {
        if (scratch[i]) {
            const PF_Err err2 = aegl::GpuDisposeWorld(ctx, scratch[i]);
            if (!err) err = err2;
        }
    }
    return err;
}

}  // namespace fx_glow
