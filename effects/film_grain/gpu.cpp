// T0-04 MRD Film Grain — GPU dispatch: one point kernel, bit-identical noise.
#include "render.h"

#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd_kernel_values.h"

namespace fx_film_grain {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdFilmGrain"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::GrainArgs a = Decode(rec, ctx.origin_x, ctx.origin_y);

    mrd::MrdFilmGrainValues v;
    v.srcPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offX = ctx.origin_x;
    v.offY = ctx.origin_y;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.invDsx = a.inv_dsx;
    v.invDsy = a.inv_dsy;
    v.amount = a.amount;
    v.size = a.size;
    v.mono = a.mono ? 1 : 0;
    v.salt = (int)a.salt;  // bit pattern; kernel casts back to unsigned

    aegl::GpuDispatch d[1];
    d[0] = {"MrdFilmGrain", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, ctx.dst, nullptr, nullptr}, 2, &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_film_grain
