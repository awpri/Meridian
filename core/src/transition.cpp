#include "mrd/transition.h"

#include <algorithm>
#include <cmath>

#include "mrd/noise.h"

namespace mrd {
namespace {

inline F4 Mix(const F4& a, const F4& b, float m) { return PremultMix(a, b, m); }

}  // namespace

template <class P>
void DissolveRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const DissolveArgs& args) {
    const float m = args.mix < 0.f ? 0.f : (args.mix > 1.f ? 1.f : args.mix);
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const F4 pa = SampleOr0(a, x + args.origin_ax, y + args.origin_ay);
            const F4 pb = SampleOr0(b, x + args.origin_bx, y + args.origin_by);
            dst.at(x, y) = Traits<P>::store(Mix(pa, pb, m));
        }
    }
}

template <class P>
void CircleWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                      const CircleWipeArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        const float py = args.layer_y0 + (float)y + 0.5f;
        for (int x = 0; x < dst.w; ++x) {
            const float px = args.layer_x0 + (float)x + 0.5f;
            const float dx = px - args.cx;
            const float dy = py - args.cy;
            const float field = std::sqrt(dx * dx + dy * dy) * args.inv_maxdist;  // WipeShade clamps

            const F4 pa = SampleOr0(a, x + args.origin_ax, y + args.origin_ay);
            const F4 pb = SampleOr0(b, x + args.origin_bx, y + args.origin_by);
            dst.at(x, y) = Traits<P>::store(
                WipeShade(field, px, py, args.progress, args.softness, args.invert, pa, pb, args.e));
        }
    }
}

template <class P>
void LineWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const LineWipeArgs& args) {
    for (int y = 0; y < dst.h; ++y) {
        const float py = args.layer_y0 + (float)y + 0.5f;
        for (int x = 0; x < dst.w; ++x) {
            const float px = args.layer_x0 + (float)x + 0.5f;
            const float field = ((px * args.dx + py * args.dy) - args.proj_min) * args.inv_proj_range;  // WipeShade clamps

            const F4 pa = SampleOr0(a, x + args.origin_ax, y + args.origin_ay);
            const F4 pb = SampleOr0(b, x + args.origin_bx, y + args.origin_by);
            dst.at(x, y) = Traits<P>::store(
                WipeShade(field, px, py, args.progress, args.softness, args.invert, pa, pb, args.e));
        }
    }
}

namespace {

// Generic wipe body: field functor -> WipeShade (timing gradient, matte, direction, premult mix, edge band / glow).
// Every shape below is one small field lambda over layer-space pixel centers.
template <class P, class FieldFn>
void WipeBody(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
              const WipeCommon& c, FieldFn field) {
    for (int y = 0; y < dst.h; ++y) {
        const float py = c.layer_y0 + (float)y + 0.5f;
        for (int x = 0; x < dst.w; ++x) {
            const float px = c.layer_x0 + (float)x + 0.5f;
            const float f = field(px, py);  // raw: WipeShade clamps it for the matte
            const F4 pa = SampleOr0(a, x + c.origin_ax, y + c.origin_ay);
            const F4 pb = SampleOr0(b, x + c.origin_bx, y + c.origin_by);
            dst.at(x, y) = Traits<P>::store(WipeShade(f, px, py, c.progress, c.softness, c.invert, pa, pb, c.e));
        }
    }
}

inline float Fract(float v) { return v - std::floor(v); }

constexpr float kTwoPi = 6.28318530717958647692f;

}  // namespace

template <class P>
void RectWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const RectWipeArgs& args) {
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float u = std::fabs(px - args.cx) * args.inv_hx;
        const float v = std::fabs(py - args.cy) * args.inv_hy;
        return u > v ? u : v;
    });
}

template <class P>
void ClockWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const ClockWipeArgs& args) {
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float ang = std::atan2(py - args.cy, px - args.cx);
        return Fract((ang - args.start_rad) / kTwoPi);
    });
}

template <class P>
void RingsWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const RingsWipeArgs& args) {
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float dx = px - args.cx;
        const float dy = py - args.cy;
        const float r = std::sqrt(dx * dx + dy * dy) * args.inv_maxdist;
        return Fract(r * args.rings);
    });
}

template <class P>
void StripesWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                       const StripesWipeArgs& args) {
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float proj = ((px * args.dx + py * args.dy) - args.proj_min) * args.inv_proj_range;
        return Fract(proj * args.stripes);
    });
}

template <class P>
void CheckerWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                       const CheckerWipeArgs& args) {
    const float cell = std::max(args.cell, 1.f);
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float fx = px * args.inv_dsx / cell;
        const float fy = py * args.inv_dsy / cell;
        const float ixf = std::floor(fx), iyf = std::floor(fy);
        const float lx = fx - ixf, ly = fy - iyf;
        const float bx = std::fabs(lx - 0.5f), by = std::fabs(ly - 0.5f);
        const float ch = args.fill == 2 ? std::sqrt(bx * bx + by * by) * 1.41421356237f
                         : args.fill == 3 ? 0.5f
                                          : 2.f * std::max(bx, by);  // 0 center, 1 edge
        const bool odd = ((int)(ixf + iyf)) & 1;
        return odd ? 0.5f + ch * 0.5f : ch * 0.5f;
    });
}

template <class P>
void DotsWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const DotsWipeArgs& args) {
    const float cell = std::max(args.cell, 1.f);
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float fx = px * args.inv_dsx / cell;
        const float fy = py * args.inv_dsy / cell;
        const float lx = Fract(fx) - 0.5f, ly = Fract(fy) - 0.5f;
        // 0 at the cell center, 1 at its corners: dots merge and complete.
        return std::sqrt(lx * lx + ly * ly) * 1.41421356237f;
    });
}

template <class P>
void DiffuseWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                       const DiffuseWipeArgs& args) {
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        return Hash01((uint32_t)(int32_t)std::floor(px * args.inv_dsx),
                      (uint32_t)(int32_t)std::floor(py * args.inv_dsy), args.salt);
    });
}

template <class P>
void WedgeWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const WedgeWipeArgs& args) {
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float ang = std::atan2(py - args.cy, px - args.cx);
        const float w = Fract((ang - args.start_rad) / kTwoPi);
        return 1.f - 2.f * std::fabs(w - 0.5f);  // 0 at start direction, 1 opposite
    });
}

template <class P>
void StarWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                    const StarWipeArgs& args) {
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float dx = px - args.cx;
        const float dy = py - args.cy;
        const float r = std::sqrt(dx * dx + dy * dy) * args.inv_maxdist;
        const float ang = std::atan2(dy, dx);
        // lobe = 1 on a ray, 0 between rays; sharp reshapes the profile
        // (sharp 1 reproduces the original cosine star exactly).
        const float lobe = 0.5f - 0.5f * std::cos(args.points * (ang - args.rot_rad));
        const float shape = (1.f - args.depth) + args.depth * std::pow(lobe, args.sharp);
        return r / std::max(shape, 1e-3f);  // raw (past 1 between the rays): WipeShade clamps it for the matte
    });
}

template <class P>
void MultiWedgeWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                          const MultiWedgeWipeArgs& args) {
    const float period = kTwoPi / std::max(args.count, 1.f);
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float ang = std::atan2(py - args.cy, px - args.cx);
        const float w = Fract((ang - args.start_rad) / period);
        return 1.f - 2.f * std::fabs(w - 0.5f);
    });
}

template <class P>
void TilesWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const TilesWipeArgs& args) {
    const float cell = std::max(args.cell, 1.f);
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float fx = px * args.inv_dsx / cell;
        const float fy = py * args.inv_dsy / cell;
        const float ixf = std::floor(fx), iyf = std::floor(fy);
        const float lx = fx - ixf, ly = fy - iyf;
        const float bx = std::fabs(lx - 0.5f), by = std::fabs(ly - 0.5f);
        const float ch = args.fill == 2 ? std::sqrt(bx * bx + by * by) * 1.41421356237f
                         : args.fill == 3 ? 0.5f
                                          : 2.f * std::max(bx, by);
        return (ixf + iyf + ch) * args.inv_diag;  // raw, as the kernel: WipeShade clamps it for the matte
    });
}

template <class P>
void PointillizeWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                           const PointillizeWipeArgs& args) {
    const float cell = std::max(args.cell, 1.f);
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float fx = px * args.inv_dsx / cell;
        const float fy = py * args.inv_dsy / cell;
        const float ixf = std::floor(fx), iyf = std::floor(fy);
        const float lx = fx - ixf - 0.5f, ly = fy - iyf - 0.5f;
        const float ax = std::fabs(lx), ay = std::fabs(ly);
        const float dot = args.shape == 2 ? 2.f * std::max(ax, ay)     // square
                          : args.shape == 3 ? ax + ay                  // diamond
                                            : std::sqrt(lx * lx + ly * ly) *
                                                  1.41421356237f;      // round, 0..1 corner
        const float order = Hash01((uint32_t)(int32_t)ixf, (uint32_t)(int32_t)iyf, args.salt);
        return args.anim == 2 ? order
               : args.anim == 3 ? dot
                                : order * 0.6f + dot * 0.4f;
    });
}

template <class P>
void FbmWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                   const FbmWipeArgs& args) {
    const float scale = std::max(args.scale, 4.f);
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        float fx = px * args.inv_dsx;
        float fy = py * args.inv_dsy;
        if (args.distort > 0.f) {
            // Both warp components sample at the ORIGINAL position (kernel
            // mirrors this exactly — do not fold the += into the sampling).
            const float wx =
                (Fbm01(fx, fy, scale * 2.f, args.salt ^ 0x27220A95u, 2) - 0.5f) * 2.f *
                args.distort;
            const float wy =
                (Fbm01(fx, fy, scale * 2.f, args.salt ^ 0x68E31DA4u, 2) - 0.5f) * 2.f *
                args.distort;
            fx += wx;
            fy += wy;
        }
        const float n = Fbm01(fx, fy, scale, args.salt, args.octaves);
        return (n - 0.5f) * 2.4f + 0.5f;  // contrast-expand; WipeShade clamps (for the matte)
    });
}

template <class P>
void CellularWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                        const CellularWipeArgs& args) {
    const float cell = std::max(args.cell, 4.f);
    // Per-metric F1 normalization so bubbles still finish near progress 1.
    const float norm = args.metric == 2 ? 1.05f : args.metric == 3 ? 0.55f : 0.75f;
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        float f1, f2;
        Cellular2(px * args.inv_dsx, py * args.inv_dsy, cell, args.salt, &f1, &f2,
                  args.metric);
        // Kernel mirrors these exact expressions via MrdCellularF1/Edge.
        return args.mode == 1 ? f1 * norm : 1.f - (f2 - f1) * 1.6f;
    });
}

template <class P>
void WeaveWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const WeaveWipeArgs& args) {
    const float band = std::max(args.band, 2.f);
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float ox = px * args.inv_dsx - args.cx;
        const float oy = py * args.inv_dsy - args.cy;
        const float rx = args.cos_r * ox + args.sin_r * oy;
        const float ry = args.cos_r * oy - args.sin_r * ox;
        const int col = (int)std::floor(rx / band);
        const int row = (int)std::floor(ry / band);
        return (((col + row) & 1) == 0) ? (ry - args.y_min) * args.inv_y_range
                                        : (rx - args.x_min) * args.inv_x_range;
    });
}

template <class P>
void MoireWipeRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                     const MoireWipeArgs& args) {
    WipeBody(a, b, dst, args.c, [&](float px, float py) {
        const float d1x = px - args.c1x, d1y = py - args.c1y;
        const float d2x = px - args.c2x, d2y = py - args.c2y;
        const float r1 = std::sqrt(d1x * d1x + d1y * d1y) * args.inv_maxdist;
        const float r2 = std::sqrt(d2x * d2x + d2y * d2y) * args.inv_maxdist;
        return 0.5f +
               0.5f * std::cos(r1 * args.freq * kTwoPi) * std::cos(r2 * args.freq * kTwoPi);
    });
}

#define MRD_WIPE_INSTANCES(FN, ARGS)                                                        \
    template void FN<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&,   \
                          const ARGS&);                                                     \
    template void FN<Px16>(const ConstView<Px16>&, const ConstView<Px16>&,                  \
                           const View<Px16>&, const ARGS&);                                 \
    template void FN<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&,   \
                          const ARGS&);

MRD_WIPE_INSTANCES(RectWipeRender, RectWipeArgs)
MRD_WIPE_INSTANCES(ClockWipeRender, ClockWipeArgs)
MRD_WIPE_INSTANCES(RingsWipeRender, RingsWipeArgs)
MRD_WIPE_INSTANCES(StripesWipeRender, StripesWipeArgs)
MRD_WIPE_INSTANCES(CheckerWipeRender, CheckerWipeArgs)
MRD_WIPE_INSTANCES(DotsWipeRender, DotsWipeArgs)
MRD_WIPE_INSTANCES(DiffuseWipeRender, DiffuseWipeArgs)
MRD_WIPE_INSTANCES(WedgeWipeRender, WedgeWipeArgs)
MRD_WIPE_INSTANCES(StarWipeRender, StarWipeArgs)
MRD_WIPE_INSTANCES(MultiWedgeWipeRender, MultiWedgeWipeArgs)
MRD_WIPE_INSTANCES(TilesWipeRender, TilesWipeArgs)
MRD_WIPE_INSTANCES(PointillizeWipeRender, PointillizeWipeArgs)
MRD_WIPE_INSTANCES(FbmWipeRender, FbmWipeArgs)
MRD_WIPE_INSTANCES(CellularWipeRender, CellularWipeArgs)
MRD_WIPE_INSTANCES(WeaveWipeRender, WeaveWipeArgs)
MRD_WIPE_INSTANCES(MoireWipeRender, MoireWipeArgs)
#undef MRD_WIPE_INSTANCES

template void DissolveRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const DissolveArgs&);
template void DissolveRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&, const DissolveArgs&);
template void DissolveRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const DissolveArgs&);
template void CircleWipeRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const CircleWipeArgs&);
template void CircleWipeRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&, const CircleWipeArgs&);
template void CircleWipeRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const CircleWipeArgs&);
template void LineWipeRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&, const LineWipeArgs&);
template void LineWipeRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const View<Px16>&, const LineWipeArgs&);
template void LineWipeRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&, const LineWipeArgs&);

}  // namespace mrd
