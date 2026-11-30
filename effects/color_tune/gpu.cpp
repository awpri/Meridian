// T0-06 MRD Color Tune — GPU dispatch: one point kernel, no intermediates.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd_kernel_values.h"

namespace fx_color_tune {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdColorTune"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::ColorTuneArgs a = Decode(rec, ctx.origin_x, ctx.origin_y);

    mrd::MrdColorTuneValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.contrast = a.contrast;
    v.brightness = a.brightness;
    v.cosSat = a.cos_sat;
    v.sinSat = a.sin_sat;

    aegl::GpuDispatch d[1];
    d[0] = {"MrdColorTune", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_color_tune
