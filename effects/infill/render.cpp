// T6-24 MRD Infill — decode + pad + CPU render (spatial infill).
#include "render.h"

#include <algorithm>
#include <cmath>

#include "aegl/infill_effect.h"
#include "aegl/warp_effect.h"
#include "effect_gen.h"

namespace fx_infill {
namespace {

// Global pad: the pyramid covers the whole layer whatever the ROI.
void Pad(const aegl::Recipe& rec, int* pad_x, int* pad_y) { aegl::WarpGlobalPad(rec, pad_x, pad_y); }

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunInfillCpu(ctx, Decode(rec));
}

}  // namespace

mrd::InfillArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_infill_gen;
    mrd::InfillArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    float lw, lh;
    aegl::WarpLayerDims(rec, &lw, &lh);
    a.lw = std::max((int)lw, 1);
    a.lh = std::max((int)lh, 1);
    a.fill_alpha = (int)rec.v[kParam_Fill] == 2 ? 1 : 0;
    a.use_alpha = (int)rec.v[kParam_MatteChannel] == 2 ? 1 : 0;
    a.invert = rec.v[kParam_InvertMatte] != 0.0 ? 1 : 0;
    a.thr = (float)(rec.v[kParam_Threshold] / 100.0);
    a.soft = (float)(rec.v[kParam_Softness] / 100.0);
    const double ds = 0.5 * (rec.dsx + rec.dsy);
    a.expand = std::min(std::max((int)std::lround(std::max(rec.v[kParam_ExpandHoles], 0.0) * ds), 0), mrd::kInfillMaxExpand);
    a.show = (int)rec.v[kParam_Show];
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
        aegl::WarpClip,  // the fill stays on the layer (global pad for the pyramid)
        nullptr,  // time_varying
    };
    return h;
}

}  // namespace fx_infill
