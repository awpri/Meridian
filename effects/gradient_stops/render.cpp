// MRD Gradient Stops — decode + CPU render (multi-stop gradient engine,
// mrd/gradstops.h). The stop set arrives decoded in Recipe::stops[0]: AEGL
// checked the arbitrary-data param out in PreRender (aegl/src/arb_stops.cpp),
// so render never touches the host's handle.
#include "render.h"

#include <algorithm>

#include "aegl/gradstops_effect.h"
#include "effect_gen.h"

namespace fx_gradient_stops {
namespace {

PF_Err RenderCpu(const aegl::CpuCtx& ctx, const aegl::Recipe& rec) {
    return aegl::RunGradStopsCpu(ctx, Decode(rec));
}

}  // namespace

mrd::GradStopsArgs Decode(const aegl::Recipe& rec) {
    using namespace fx_gradient_stops_gen;
    mrd::GradStopsArgs a;
    a.layer_x0 = (float)rec.out_rect.left;
    a.layer_y0 = (float)rec.out_rect.top;
    a.shape = std::min(std::max((int)rec.v[kParam_Shape], 1), 5);
    a.sx = (float)rec.v[kParam_Start];
    a.sy = (float)rec.v2[kParam_Start];
    a.ex = (float)rec.v[kParam_End];
    a.ey = (float)rec.v2[kParam_End];
    a.stops = rec.stops[0];  // decoded + normalized by AEGL (sorted, 1..16 stops)
    a.smooth = (int)rec.v[kParam_Interpolation] == 2 ? 1 : 0;
    a.repeat = std::min(std::max((int)rec.v[kParam_Repeat] - 1, 0), 2);
    a.opacity = (float)(rec.v[kParam_Opacity] / 100.0);
    a.dither = (float)(rec.v[kParam_Dither] / 100.0) * (2.f / 255.f);
    return a;
}

const aegl::EffectHooks& Hooks() {
    static const aegl::EffectHooks h = {
        nullptr, RenderCpu,  // a point op: no apron
#if MRD_HAS_METAL
        MetalSource(), kMetalKernelNames, kMetalKernelCount, RenderGpu,
#else
        nullptr, nullptr, 0, nullptr,
#endif
        nullptr,  // never grows the layer
        nullptr,  // time_varying: the gradient is static unless keyframed (then AE re-renders on the param)
    };
    return h;
}

}  // namespace fx_gradient_stops
