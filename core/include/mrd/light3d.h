// mrd_core: 3-D relighting from a normal map (Tier-2 T2-31) — the catalog's
// Light3D. The layer is the surface color (an ambient / diffuse pass); the
// normal layer's straight RGB encodes the surface normal, n = 2 rgb - 1
// (normalized; y flipped for Y-up maps, since image rows run down; a missing
// or transparent normal reads as facing the viewer). Up to four point lights
// at layer (x, y) and height z above the image plane (render px) shade it:
//     out = S x (ambient + kd sum_k c_k fall_k max(0, n.l_k))
//           + ks sum_k c_k fall_k max(0, n.h_k)^shininess
// with l_k the unit vector to light k, h_k = normalize(l_k + v) (Blinn; the
// viewer v = +z), fall_k = 1 / (1 + (d_k / falloff)^2) (1 when falloff is 0)
// and c_k the light's color x intensity. Alpha is the layer's. A point op:
// GPU mirror core/kernels/mrd_light3d_device.h (MrdLight3D).
#pragma once

#include <cmath>

#include "mrd/image.h"

namespace mrd {

inline constexpr int kLight3DMaxLights = 4;

struct Light3DArgs {
    int nlights = 1;
    float lp[kLight3DMaxLights][3] = {};   // positions: layer x, y and height z (render px)
    float lc[kLight3DMaxLights][3] = {};   // colors x intensity
    float amb[3] = {0.1f, 0.1f, 0.1f};    // ambient color x amount
    float kd = 1.f, ks = 0.f, shin = 20.f;
    float falloff = 0.f;                  // render px (0: none)
    int y_up = 1;                         // the normal map's green points up
    int show_normals = 0;                 // output the decoded normals as colors
    float layer_x0 = 0.f, layer_y0 = 0.f; // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;       // src coord of dst(0,0)
    int origin2_x = 0, origin2_y = 0;     // normal-map coord of dst(0,0)
};

// The unit normal a straight normal-map pixel encodes (facing the viewer when
// transparent or degenerate).
inline void Light3DNormal(const F4& c, int y_up, float* nx, float* ny, float* nz) {
    float x = 0.f, y = 0.f, z = 1.f;
    if (c.a > 1e-6f) {
        x = 2.f * c.r - 1.f;
        y = 2.f * c.g - 1.f;
        z = 2.f * c.b - 1.f;
        if (y_up != 0) y = -y;
    }
    const float l2 = x * x + y * y + z * z;
    if (l2 < 1e-12f) {
        x = 0.f;
        y = 0.f;
        z = 1.f;
    } else {
        const float inv = 1.f / std::sqrt(l2);
        x = x * inv;
        y = y * inv;
        z = z * inv;
    }
    *nx = x;
    *ny = y;
    *nz = z;
}

// normals may be empty (w == 0): a flat surface facing the viewer.
template <class P>
void Light3DRender(const ConstView<P>& src, const ConstView<P>& normals, const View<P>& dst, const Light3DArgs& a);

}  // namespace mrd
