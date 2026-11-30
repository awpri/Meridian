// mrd_core: kaleidoscope + fly's-eye renderers (maps in mrd/kaleido.h).
#include "mrd/kaleido.h"

namespace mrd {

template <class P>
void KaleidoRender(const ConstView<P>& src, const View<P>& dst, const KaleidoArgs& args) {
    WarpBody(src, dst, args.c, [&](float lx, float ly, float* sx, float* sy) {
        MapKaleido(args, lx, ly, sx, sy);
    });
}

template <class P>
void FlyEyeRender(const ConstView<P>& src, const View<P>& dst, const FlyEyeArgs& args) {
    WarpBody(src, dst, args.c, [&](float lx, float ly, float* sx, float* sy) {
        MapFlyEye(args, lx, ly, sx, sy);
    });
}

template void KaleidoRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const KaleidoArgs&);
template void KaleidoRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const KaleidoArgs&);
template void KaleidoRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const KaleidoArgs&);
template void FlyEyeRender<Px8>(const ConstView<Px8>&, const View<Px8>&, const FlyEyeArgs&);
template void FlyEyeRender<Px16>(const ConstView<Px16>&, const View<Px16>&, const FlyEyeArgs&);
template void FlyEyeRender<PxF>(const ConstView<PxF>&, const View<PxF>&, const FlyEyeArgs&);

}  // namespace mrd
