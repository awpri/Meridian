// T0-07 MRD Mosaic — pad + CPU render.
#include "render.h"

#include <cmath>

#include "aegl/mrd_views.h"
#include "effect_gen.h"

namespace fx_mosaic {
namespace {

void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    // A cell's center can sit up to one full cell away (in render px).
    const float cell = (float)rec.v[fx_mosaic_gen::kParam_CellSize];
    *pad_x = (int)std::ceil(cell * rec.dsx) + 1;
    *pad_y = (int)std::ceil(cell * rec.dsy) + 1;
}

bool ClipToInput(const aegl::Recipe&) {
    return true;  // samples an apron but never grows the layer
}

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    const mrd::MosaicArgs args = Decode(rec, ctx.origin_x, ctx.origin_y);
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            mrd::MosaicRender(aegl::SrcView<mrd::Px8>(ctx.src), aegl::DstView<mrd::Px8>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB64:
            mrd::MosaicRender(aegl::SrcView<mrd::Px16>(ctx.src), aegl::DstView<mrd::Px16>(ctx.dst), args);
            return PF_Err_NONE;
        case PF_PixelFormat_ARGB128:
            mrd::MosaicRender(aegl::SrcView<mrd::PxF>(ctx.src), aegl::DstView<mrd::PxF>(ctx.dst), args);
            return PF_Err_NONE;
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

}  // namespace

mrd::MosaicArgs Decode(const aegl::Recipe& rec, int ox, int oy) {
    using namespace fx_mosaic_gen;
    mrd::MosaicArgs a;
    a.cell = (float)rec.v[kParam_CellSize];
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.origin_x = ox;
    a.origin_y = oy;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad,
        RenderCpu,
#if MRD_HAS_METAL
        MetalSource(),
        kMetalKernelNames,
        kMetalKernelCount,
        RenderGpu,
#else
        nullptr,
        nullptr,
        0,
        nullptr,
#endif
        ClipToInput,
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_mosaic
