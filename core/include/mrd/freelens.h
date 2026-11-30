// mrd_core: the free-lens engine (Tier-2 T2-18) — a lens flare designed
// element by element. Up to six elements sit on the flare axis at
// c = light + (pivot - light) x pos (0: on the light, 1: on the pivot, beyond
// either end too); each draws one shape in units of its size s:
//   glow     exp(-2 r^2)                                   r = |d| / s
//   disc     1 - smoothstep(1 - soft, 1, r)
//   ring     a band at r = 1 of half-width max(soft, 0.02): (1 - |r - 1| / w)^2
//   polygon  a disc in the sides-gon metric (flat edges, turned by rot)
//   streak   exp(-2 (along / s)^2) x exp(-2 (across / (0.02 s + 0.5))^2), along rot
//   star     |cos(sides / 2 x (angle - rot))|^(2 + 30 (1 - soft)) x exp(-r)
// per channel with the size scaled by (1 - disp, 1, 1 + disp) (chromatic
// dispersion), x intensity x color x brightness; the light is added over the
// layer (or alone). GPU mirror: core/kernels/mrd_freelens_device.h.
#pragma once

#include "mrd/image.h"

namespace mrd {

inline constexpr int kLensMaxElements = 6;

enum LensElementKind : int { kLeOff = 1, kLeGlow, kLeDisc, kLeRing, kLePolygon, kLeStreak, kLeStar };

struct LensElement {
    int kind = kLeOff;
    int sides = 6;
    float pos = 0.f, size = 10.f, soft = 0.3f, inten = 1.f;
    float col[3] = {1.f, 1.f, 1.f};
    float rot = 0.f, disp = 0.f;
};

struct FreeLensArgs {
    float lx = 0.f, ly = 0.f;  // light (layer render px)
    float px = 0.f, py = 0.f;  // pivot
    float bright = 1.f;
    int only = 0;
    LensElement e[kLensMaxElements];
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;        // src coord of dst(0,0)
};

// One element's value at offset (dx, dy) from its center for size s.
float LensShape(const LensElement& e, float dx, float dy, float s);

template <class P>
void FreeLensRender(const ConstView<P>& src, const View<P>& dst, const FreeLensArgs& args);

}  // namespace mrd
