// mrd_core: the multi-stop gradient render engine behind MRD Gradient Stops — a
// gradient parameter along a shape (linear, radial, angular, reflected, diamond)
// evaluated through a stop set (mrd/gradstops.h: GradPremul, premultiplied blend)
// and composited over the layer by opacity, with optional hash dither.
// GPU mirror: core/kernels/mrd_gradstops_device.h (statement-for-statement).
#pragma once
#include "mrd/gradstops.h"
#include "mrd/image.h"

namespace mrd {

struct GradStopsArgs {
    int shape = 1;                 // 1 linear, 2 radial, 3 angular, 4 reflected, 5 diamond
    int repeat = 0;                // 0 none (clamp), 1 repeat, 2 mirror
    int smooth = 0;                // 1 = smoothstep between stops
    float sx = 0.f, sy = 0.f;      // start (layer render px)
    float ex = 1.f, ey = 0.f;      // end
    float opacity = 1.f;           // 0..1
    float dither = 0.f;            // +- amplitude in value units (e.g. 2/255 x amount)
    GradStops stops;
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;        // src coord of dst(0,0)
};

// The gradient parameter t (0..1 after repeat / clamp) at layer point (lx, ly).
float GradStopsParam(const GradStopsArgs& a, float lx, float ly);

template <class P>
void GradStopsRender(const ConstView<P>& src, const View<P>& dst, const GradStopsArgs& args);

}  // namespace mrd
