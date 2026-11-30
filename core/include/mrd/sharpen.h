// mrd_core: unsharp-mask sharpen — CPU reference path (T0-02).
// out.rgb = src.rgb + amount * (src.rgb - gaussblur(src).rgb); alpha passes
// through untouched (sharpening alpha causes matte fringing). The internal
// blur runs entirely in float (no intermediate quantization at 8/16bpc) with
// HoldFrame (clamp) edges, so the mask is well-defined at frame borders and
// the output never extends the layer.
#pragma once
#include "mrd/blur.h"
#include "mrd/image.h"

namespace mrd {

struct SharpenArgs {
    float amount = 1.f;       // unsharp gain k (UI percent / 100)
    float width_x = 5.f;      // blur widths in render px (downsample-scaled)
    float width_y = 5.f;
    int origin_x = 0;         // dst(0,0) corresponds to src(origin_x, origin_y)
    int origin_y = 0;
};

template <class P>
void SharpenRender(const ConstView<P>& src, const View<P>& dst, const SharpenArgs& args);

}  // namespace mrd
