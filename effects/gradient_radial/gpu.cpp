// T0-09 MRD Radial Gradient — GPU dispatch: one generator kernel.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd_kernel_values.h"

namespace fx_gradient_radial {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdGradientRadial"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::RadialGradientArgs a = Decode(rec, ctx.origin_x, ctx.origin_y);

    mrd::MrdGradientRadialValues v;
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
    v.invRadius = a.inv_radius;
    v.innerR = a.inner[0];
    v.innerG = a.inner[1];
    v.innerB = a.inner[2];
    v.outerR = a.outer[0];
    v.outerG = a.outer[1];
    v.outerB = a.outer[2];
    v.falloff = (int)a.falloff;
    v.blend = a.blend;

    aegl::GpuDispatch d[1];
    d[0] = {"MrdGradientRadial", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_gradient_radial
