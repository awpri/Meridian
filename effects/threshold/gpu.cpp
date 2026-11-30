// T0-08 MRD Threshold — GPU dispatch: one point kernel, no intermediates.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd_kernel_values.h"

namespace fx_threshold {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdThreshold"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    using namespace fx_threshold_gen;

    mrd::MrdThresholdValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.level = (float)rec.v[kParam_Level];
    v.softness = (float)rec.v[kParam_Softness];
    v.invert = rec.v[kParam_Invert] != 0.0 ? 1 : 0;

    aegl::GpuDispatch d[1];
    d[0] = {"MrdThreshold", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_threshold
