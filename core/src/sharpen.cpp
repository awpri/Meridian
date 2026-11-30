#include "mrd/sharpen.h"

#include <vector>

namespace mrd {

template <class P>
void SharpenRender(const ConstView<P>& src, const View<P>& dst, const SharpenArgs& args) {
    // Full-float copy of the checked-out source so the blurred mask never
    // quantizes at 8/16bpc.
    std::vector<PxF> src_f((size_t)src.w * src.h);
    for (int y = 0; y < src.h; ++y) {
        const P* row = src.row(y);
        PxF* out = &src_f[(size_t)y * src.w];
        for (int x = 0; x < src.w; ++x) {
            const F4 c = Traits<P>::load(row[x]);
            out[x] = Traits<PxF>::store(c);
        }
    }
    const ConstView<PxF> src_fv{src_f.data(), src.w, src.h,
                                (std::ptrdiff_t)(src.w * sizeof(PxF))};

    // Blur the float source into a dst-sized plane (same origins as the output).
    std::vector<PxF> blur_f((size_t)dst.w * dst.h);
    const View<PxF> blur_fv{blur_f.data(), dst.w, dst.h,
                            (std::ptrdiff_t)(dst.w * sizeof(PxF))};
    BlurArgs bargs;
    bargs.width_x = args.width_x;
    bargs.width_y = args.width_y;
    bargs.filter = BlurFilter::Gauss;
    bargs.edge = EdgeMode::HoldFrame;
    bargs.origin_x = args.origin_x;
    bargs.origin_y = args.origin_y;
    BlurRender(src_fv, blur_fv, bargs);

    // Combine. dst is clipped to the input (aegl clip hook), so src taps are
    // always in bounds.
    const float k = args.amount;
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const F4 s = Traits<P>::load(src.at(x + args.origin_x, y + args.origin_y));
            const F4 b = Traits<PxF>::load(blur_fv.at(x, y));
            F4 o;
            o.r = s.r + k * (s.r - b.r);
            o.g = s.g + k * (s.g - b.g);
            o.b = s.b + k * (s.b - b.b);
            o.a = s.a;  // alpha untouched
            dst.at(x, y) = Traits<P>::store(o);
        }
    }
}

template void SharpenRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const SharpenArgs&);
template void SharpenRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const SharpenArgs&);
template void SharpenRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const SharpenArgs&);

}  // namespace mrd
