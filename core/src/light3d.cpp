// mrd_core: 3-D relighting from a normal map (see mrd/light3d.h). Device
// mirror: core/kernels/mrd_light3d_device.h — same statements, same order.
#include "mrd/light3d.h"

#include <cmath>

namespace mrd {

template <class P>
void Light3DRender(const ConstView<P>& src, const ConstView<P>& normals, const View<P>& dst, const Light3DArgs& a) {
    const int nl = a.nlights < 1 ? 1 : (a.nlights > kLight3DMaxLights ? kLight3DMaxLights : a.nlights);
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const int sx = x + a.origin_x, sy = y + a.origin_y;
            const F4 S = (sx >= 0 && sy >= 0 && sx < src.w && sy < src.h) ? Traits<P>::load(src.at(sx, sy)) : F4{};
            const int nxi = x + a.origin2_x, nyi = y + a.origin2_y;
            const F4 N = (nxi >= 0 && nyi >= 0 && nxi < normals.w && nyi < normals.h)
                             ? Traits<P>::load(normals.at(nxi, nyi))
                             : F4{};
            float nx, ny, nz;
            Light3DNormal(N, a.y_up, &nx, &ny, &nz);
            if (a.show_normals != 0) {
                dst.at(x, y) = Traits<P>::store(F4{0.5f + 0.5f * nx, 0.5f - 0.5f * ny, 0.5f + 0.5f * nz, S.a});
                continue;
            }
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            float dr = a.amb[0], dg = a.amb[1], db = a.amb[2];
            float sr = 0.f, sg = 0.f, sb = 0.f;
            for (int k = 0; k < nl; ++k) {
                const float ux0 = a.lp[k][0] - lx, uy0 = a.lp[k][1] - ly, uz0 = a.lp[k][2];
                const float d = std::sqrt(ux0 * ux0 + uy0 * uy0 + uz0 * uz0);
                const float inv = 1.f / (d > 1e-6f ? d : 1e-6f);
                const float ux = ux0 * inv, uy = uy0 * inv, uz = uz0 * inv;
                float fall = 1.f;
                if (a.falloff > 0.f) {
                    const float q = d / a.falloff;
                    fall = 1.f / (1.f + q * q);
                }
                const float ndl = nx * ux + ny * uy + nz * uz;
                const float df = (ndl > 0.f ? ndl : 0.f) * fall * a.kd;
                dr += df * a.lc[k][0];
                dg += df * a.lc[k][1];
                db += df * a.lc[k][2];
                if (a.ks > 0.f && ndl > 0.f) {
                    const float hx = ux, hy = uy, hz = uz + 1.f;
                    const float hn = 1.f / std::sqrt(hx * hx + hy * hy + hz * hz);
                    const float ndh = (nx * hx + ny * hy + nz * hz) * hn;
                    const float sp = a.ks * std::pow(ndh > 0.f ? ndh : 0.f, a.shin) * fall;
                    sr += sp * a.lc[k][0];
                    sg += sp * a.lc[k][1];
                    sb += sp * a.lc[k][2];
                }
            }
            dst.at(x, y) = Traits<P>::store(F4{S.r * dr + sr, S.g * dg + sg, S.b * db + sb, S.a});
        }
}

template void Light3DRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const Light3DArgs&);
template void Light3DRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&,
                                  const Light3DArgs&);
template void Light3DRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const Light3DArgs&);

}  // namespace mrd
