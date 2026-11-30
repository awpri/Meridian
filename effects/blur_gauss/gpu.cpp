// T0-01 MRD Gauss Blur — GPU dispatch (Metal today; CUDA/DX reuse the same
// kernel file when INF-08 lands). Two passes: horizontal into an intermediate
// GPU world with a vertical apron, then vertical into the output. Structure
// mirrors the CPU path in core/src/blur.cpp exactly, for parity.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd/blur.h"
#include "mrd_kernel_values.h"

namespace fx_blur_gauss {
namespace {

using BlurPassValues = mrd::MrdBlurPassValues;  // ABI pinned in core/kernels

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdBlurPass"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const BlurSetup s = DecodeSetup(rec);
    const int ry = s.radius_y;

    PF_EffectWorld* inter = nullptr;
    PF_Err err = aegl::GpuCreateWorld(ctx, ctx.dst->width, ctx.dst->height + 2 * ry, &inter);
    if (err) return err;

    BlurPassValues h;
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
    h.filter = s.filter;
    h.edge = s.edge;
    h.width = s.width_x;
    h.covOff = ctx.origin_x;
    h.covExtent = ctx.src->width;

    BlurPassValues v;
    v.srcPitch = (int)(inter->rowbytes / kBytesPerPixel);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
    v.in16f = 0;
    v.srcW = inter->width;
    v.srcH = inter->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = 0;
    v.offY = ry;  // dst(x,y) reads inter(x, y + ry + k); always in the apron
    v.horiz = 0;
    v.radius = ry;
    v.filter = s.filter;
    v.edge = s.edge;  // sampling never leaves the intermediate, but Repeat's
                      // vertical coverage window is applied in this pass
    v.width = s.width_y;
    v.covOff = ctx.origin_y;
    v.covExtent = ctx.src->height;

    aegl::GpuDispatch d[2];
    d[0] = {"MrdBlurPass", (unsigned)inter->width, (unsigned)inter->height,
            {ctx.src, inter, nullptr, nullptr}, 2, &h, sizeof(h)};
    d[1] = {"MrdBlurPass", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {inter, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};

    err = aegl::GpuRun(ctx, d, 2);

    const PF_Err err2 = aegl::GpuDisposeWorld(ctx, inter);
    return err ? err : err2;
}

}  // namespace fx_blur_gauss
