// T0-05 MRD Vignette — GPU dispatch: one point kernel, field precomputed host-side.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd_kernel_values.h"

namespace fx_vignette {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdVignette"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::VignetteArgs a = Decode(rec, ctx.origin_x, ctx.origin_y);

    mrd::MrdVignetteValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.cx = a.cx;
    v.cy = a.cy;
    v.invRx = a.inv_rx;
    v.invRy = a.inv_ry;
    v.inner = a.inner;
    v.outer = a.outer;
    v.amount = a.amount;
    v.exponent = a.exponent;

    aegl::GpuDispatch d[1];
    d[0] = {"MrdVignette", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_vignette
