// T8-12 MRD Line Wipe — GPU dispatch: one two-input kernel.
#include "render.h"

#include "aegl/wipe_effect.h"
#include "effect_gen.h"
#include "kernels_metal.h"  // build-generated: kMrdMetalSource[]
#include "mrd_kernel_values.h"

namespace fx_wipe_line {
namespace {

constexpr int kBytesPerPixel = 16;  // PF_PixelFormat_GPU_BGRA128

}  // namespace

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdLineWipe"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::LineWipeArgs a = Decode(rec);
    const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;  // placeholder bind when absent

    mrd::MrdLineWipeValues v;
    v.aPitch = (int)(ctx.src->rowbytes / kBytesPerPixel);
    v.bPitch = (int)(b->rowbytes / kBytesPerPixel);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBytesPerPixel);
    v.in16f = 0;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.aW = ctx.src->width;
    v.aH = ctx.src->height;
    v.bW = b->width;
    v.bH = b->height;
    v.offAX = ctx.origin_x;
    v.offAY = ctx.origin_y;
    v.offBX = ctx.origin2_x;
    v.offBY = ctx.origin2_y;
    v.hasB = ctx.src2 ? 1 : 0;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.dirX = a.dx;
    v.dirY = a.dy;
    v.projMin = a.proj_min;
    v.invProjRange = a.inv_proj_range;
    v.progress = a.progress;
    v.softness = a.softness;
    v.invert = a.invert ? 1 : 0;
    aegl::FillWipeEdgeValues(v.e, a.e);

    aegl::GpuDispatch d[1];
    d[0] = {"MrdLineWipe", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height,
            {ctx.src, b, ctx.dst, nullptr}, 3, &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_wipe_line
