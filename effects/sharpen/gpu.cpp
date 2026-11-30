// T0-02 MRD Sharpen — GPU dispatch: shared blur pass (H, V) into a blurred
// intermediate, then the combine kernel. Structure mirrors mrd::SharpenRender.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd/blur.h"
#include "mrd_kernel_values.h"

namespace fx_sharpen {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdBlurPass", "MrdSharpenCombine"};
const int kMetalKernelCount = 2;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const SharpenSetup s = DecodeSetup(rec);
    const int ry = s.radius_y;

    PF_EffectWorld* inter = nullptr;    // H-blurred, with vertical apron
    PF_EffectWorld* blurred = nullptr;  // fully blurred, dst-sized
    PF_Err err = aegl::GpuCreateWorld(ctx, ctx.dst->width, ctx.dst->height + 2 * ry, &inter);
    if (!err) err = aegl::GpuCreateWorld(ctx, ctx.dst->width, ctx.dst->height, &blurred);

    if (!err) {
        mrd::MrdBlurPassValues h;
        h.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
        h.dstPitch = (int)(inter->rowbytes / kBytesPerPixel);
        h.in16f = 0;
        h.srcW = ctx.src->width;
        h.srcH = ctx.src->height;
        h.dstW = inter->width;
        h.dstH = inter->height;
        h.offX = ctx.origin_x;
        h.offY = ctx.origin_y - ry;
        h.horiz = 1;
        h.radius = s.radius_x;
        h.filter = (int)mrd::BlurFilter::Gauss;
        h.edge = (int)mrd::EdgeMode::HoldFrame;
        h.width = s.width_x;
        h.covOff = ctx.origin_x;
        h.covExtent = ctx.src->width;

        mrd::MrdBlurPassValues v = h;
        v.srcPitch = (int)(inter->rowbytes / kBytesPerPixel);
        v.dstPitch = (int)(blurred->rowbytes / kBytesPerPixel);
        v.srcW = inter->width;
        v.srcH = inter->height;
        v.dstW = blurred->width;
        v.dstH = blurred->height;
        v.offX = 0;
        v.offY = ry;
        v.horiz = 0;
        v.radius = ry;
        v.width = s.width_y;
        v.covOff = ctx.origin_y;
        v.covExtent = ctx.src->height;

        mrd::MrdSharpenCombineValues c;
        c.origPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
        c.blurPitch = (int)(blurred->rowbytes / kBytesPerPixel);
        c.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
        c.in16f = 0;
        c.dstW = ctx.dst->width;
        c.dstH = ctx.dst->height;
        c.offX = ctx.origin_x;
        c.offY = ctx.origin_y;
        c.amount = s.amount;

        aegl::GpuDispatch d[3];
        d[0] = {"MrdBlurPass", (unsigned)inter->width, (unsigned)inter->height,
                {ctx.src, inter, nullptr, nullptr}, 2, &h, sizeof(h)};
        d[1] = {"MrdBlurPass", (unsigned)blurred->width, (unsigned)blurred->height,
                {inter, blurred, nullptr, nullptr}, 2, &v, sizeof(v)};
        d[2] = {"MrdSharpenCombine", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
                {ctx.src, blurred, ctx.dst, nullptr}, 3, &c, sizeof(c)};
        err = aegl::GpuRun(ctx, d, 3);
    }

    if (blurred) {
        const PF_Err err2 = aegl::GpuDisposeWorld(ctx, blurred);
        if (!err) err = err2;
    }
    if (inter) {
        const PF_Err err2 = aegl::GpuDisposeWorld(ctx, inter);
        if (!err) err = err2;
    }
    return err;
}

}  // namespace fx_sharpen
