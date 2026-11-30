// T8-76 MRD Film Dissolve — GPU dispatch (one MrdFilmDissolve pass).
#include "render.h"

#include <algorithm>

#include "effect_gen.h"
#include "kernels_metal.h"
#include "mrd_kernel_values.h"

namespace fx_film_dissolve {

const char* MetalSource() { return kMrdMetalSource; }
const char* const kMetalKernelNames[] = {"MrdFilmDissolve"};
const int kMetalKernelCount = 1;

PF_Err RenderGpu(const aegl::GpuCtx& ctx, const aegl::Recipe& rec) {
    using namespace fx_film_dissolve_gen;
    constexpr int kBpp = 16;  // PF_PixelFormat_GPU_BGRA128
    const PF_EffectWorld* b = ctx.src2 ? ctx.src2 : ctx.src;
    mrd::MrdFilmDissolveValues v;
    v.aPitch = (int)(ctx.src->rowbytes / kBpp);
    v.bPitch = (int)(b->rowbytes / kBpp);
    v.dstPitch = (int)(ctx.dst->rowbytes / kBpp);
    v.in16f = 0;
    v.aW = ctx.src->width;
    v.aH = ctx.src->height;
    v.bW = b->width;
    v.bH = b->height;
    v.dstW = ctx.dst->width;
    v.dstH = ctx.dst->height;
    v.offAX = ctx.origin_x;
    v.offAY = ctx.origin_y;
    v.offBX = ctx.src2 ? ctx.origin2_x : 0;
    v.offBY = ctx.src2 ? ctx.origin2_y : 0;
    v.hasB = ctx.src2 ? 1 : 0;
    float t = (float)rec.v[kParam_Progress] / 100.f;
    v.mix = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    v.gamma = (float)std::max(rec.v[kParam_Gamma], 1.0);
    aegl::GpuDispatch d[1];
    d[0] = {"MrdFilmDissolve", (unsigned)ctx.dst->width, (unsigned)ctx.dst->height, {ctx.src, b, ctx.dst, nullptr}, 3,
            &v, sizeof(v)};
    return aegl::GpuRun(ctx, d, 1);
}

}  // namespace fx_film_dissolve
