// T0-07 MRD Mosaic Average — decode + pad + CPU render (averaged-cell mosaic).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/cellavg_effect.h"
#include "effect_gen.h"

namespace fx_mosaic_average {
namespace {

// A cell touching the ROI can reach one cell (render px) past it.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) {
    const double cell = std::max(rec.v[fx_mosaic_average_gen::kParam_CellSize], 1.0);
    *pad_x = (int)std::ceil(cell * rec.dsx) + 2;
    *pad_y = (int)std::ceil(cell * rec.dsy) + 2;
}

bool ClipToInput(const aegl::Recipe&) { return true; }  // samples an apron, never grows the layer

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunCellAvgCpu(ctx, Decode(rec));
}

}  // namespace

mrd::CellAvgArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_mosaic_average_gen;
    mrd::CellAvgArgs a;
    a.cell = (float)std::max(rec.v[kParam_CellSize], 1.0);
    a.inv_dsx = rec.dsx > 0.f ? 1.f / rec.dsx : 1.f;
    a.inv_dsy = rec.dsy > 0.f ? 1.f / rec.dsy : 1.f;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        Pad, RenderCpu,
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        ClipToInput,  // samples an apron but never grows the layer
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_mosaic_average
