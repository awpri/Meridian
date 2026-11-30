#include "mrd/grain.h"

#include "mrd/noise.h"

namespace mrd {

template <class P>
void GrainRender(const ConstView<P>& src, const View<P>& dst, const GrainArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        const float fy = (args.layer_y0 + (float)y + 0.5f) * args.inv_dsy;
        for (int x = 0; x < dst.w; ++x) {
            const float fx = (args.layer_x0 + (float)x + 0.5f) * args.inv_dsx;
            const F4 s = Traits<P>::load(src.at(x + args.origin_x, y + args.origin_y));

            F4 o = s;
            if (args.mono) {
                const float n = ValueNoiseTri(fx, fy, args.size, args.salt) * args.amount;
                o.r += n;
                o.g += n;
                o.b += n;
            } else {
                // Per-channel salts decorrelate the fields (kernel mirrors this).
                o.r += ValueNoiseTri(fx, fy, args.size, args.salt ^ 0x68BC21EBu) * args.amount;
                o.g += ValueNoiseTri(fx, fy, args.size, args.salt ^ 0xD1B54A33u) * args.amount;
                o.b += ValueNoiseTri(fx, fy, args.size, args.salt ^ 0x2545F491u) * args.amount;
            }
            dst.at(x, y) = Traits<P>::store(o);  // alpha untouched via o = s
        }
    }
}

template void GrainRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const GrainArgs&);
template void GrainRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const GrainArgs&);
template void GrainRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const GrainArgs&);

}  // namespace mrd
