// mrd_core: depth compositing (see mrd/zcomp.h). Device mirror:
// core/kernels/mrd_zcomp_device.h — same statements, same order.
#include "mrd/zcomp.h"

namespace mrd {
namespace {

template <class P>
inline F4 ZTap(const ConstView<P>& v, int x, int y) {
    if (v.w <= 0 || x < 0 || y < 0 || x >= v.w || y >= v.h) return F4{};
    return Traits<P>::load(v.at(x, y));
}

// Premultiplied top over bottom: premultiplied rgb, alpha.
inline F4 ZOver(const F4& t, const F4& b) {
    const float oa = t.a + b.a * (1.f - t.a);
    const float r = t.r * t.a + b.r * b.a * (1.f - t.a);
    const float g = t.g * t.a + b.g * b.a * (1.f - t.a);
    const float bl = t.b * t.a + b.b * b.a * (1.f - t.a);
    return F4{r, g, bl, oa};
}

}  // namespace

template <class P>
void ZCompRender(const ConstView<P>& A, const ConstView<P>& B, const ConstView<P>& DA, const ConstView<P>& DB,
                 const View<P>& dst, const ZCompArgs& a) {
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const float da = ZCompDepth(ZTap(DA, x + a.origin_da_x, y + a.origin_da_y), DA.w > 0 ? 1 : 0, a.invert);
            const float db = ZCompDepth(ZTap(DB, x + a.origin_db_x, y + a.origin_db_y), DB.w > 0 ? 1 : 0, a.invert);
            const float w = ZCompFront(da, db, a);
            F4 o;
            if (a.show == 2) {
                o = F4{w, w, w, 1.f};
            } else if (a.show == 3) {
                float v = 0.5f + (db - (da + a.offset));
                v = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
                o = F4{v, v, v, 1.f};
            } else {
                const F4 pa = ZTap(A, x + a.origin_x, y + a.origin_y);
                const F4 pb = ZTap(B, x + a.origin_b_x, y + a.origin_b_y);
                const F4 ab = ZOver(pa, pb), ba = ZOver(pb, pa);
                const float oa = w * ab.a + (1.f - w) * ba.a;
                const float inv = oa > 1e-6f ? 1.f / oa : 0.f;
                o = F4{(w * ab.r + (1.f - w) * ba.r) * inv, (w * ab.g + (1.f - w) * ba.g) * inv,
                       (w * ab.b + (1.f - w) * ba.b) * inv, oa};
            }
            dst.at(x, y) = Traits<P>::store(o);
        }
}

template void ZCompRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const ConstView<Px8>&,
                               const ConstView<Px8>&, const View<Px8>&, const ZCompArgs&);
template void ZCompRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const ConstView<Px16>&,
                                const ConstView<Px16>&, const View<Px16>&, const ZCompArgs&);
template void ZCompRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const ConstView<PxF>&,
                               const ConstView<PxF>&, const View<PxF>&, const ZCompArgs&);

}  // namespace mrd
