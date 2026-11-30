// mrd_core: Tier-8 batch 7 — luma / static / diffuse / tile-scatter
// transitions. Each has a single-dispatch GPU mirror in its effect's
// .kernel; keep the float expression ORDER identical (parity).
#include "mrd/transition_x.h"

#include <algorithm>
#include <cmath>

namespace mrd {

template <class P>
void LumaDissolveRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                        const LumaDissolveArgs& args) {
    const WipeCommon& c = args.c;
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const F4 pa = SampleOr0(a, x + c.origin_ax, y + c.origin_ay);
            const F4 pb = SampleOr0(b, x + c.origin_bx, y + c.origin_by);
            float f;
            if (args.source == 1) {
                f = LumaPremult01(pa);
            } else if (args.source == 2) {
                f = LumaPremult01(pb);
            } else {
                f = 0.5f * (LumaPremult01(pa) + LumaPremult01(pb));
            }
            const float m = TransitionMatte(f, c.progress, c.softness, c.invert);
            dst.at(x, y) = Traits<P>::store(PremultMix(pa, pb, m));
        }
    }
}

template <class P>
void StaticDissolveRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                          const StaticDissolveArgs& args) {
    const WipeCommon& c = args.c;
    const float size = std::max(args.size, 1.f);
    const float k = args.static_amount * ThroughEnvelope(c.progress);
    for (int y = 0; y < dst.h; ++y) {
        const float fy = (c.layer_y0 + (float)y + 0.5f) * args.inv_dsy;
        for (int x = 0; x < dst.w; ++x) {
            const float fx = (c.layer_x0 + (float)x + 0.5f) * args.inv_dsx;
            float f;
            if (args.style == 2) {
                // Smooth speckle: value noise, contrast-expanded so the
                // progress ramp spans the pattern (WipeBody-style clamp).
                f = (ValueNoise01(fx, fy, size, args.salt) - 0.5f) * 2.2f + 0.5f;
            } else {
                f = Hash01((uint32_t)(int32_t)std::floor(fx / size),
                           (uint32_t)(int32_t)std::floor(fy / size), args.salt);
            }
            f = f < 0.f ? 0.f : (f > 1.f ? 1.f : f);
            const float m = TransitionMatte(f, c.progress, c.softness, c.invert);
            const F4 pa = SampleOr0(a, x + c.origin_ax, y + c.origin_ay);
            const F4 pb = SampleOr0(b, x + c.origin_bx, y + c.origin_by);
            F4 o = PremultMix(pa, pb, m);
            if (k > 0.f) {
                const float n = Hash01((uint32_t)(int32_t)std::floor(fx),
                                       (uint32_t)(int32_t)std::floor(fy), args.static_salt);
                o.r = o.r + (n - o.r) * k;
                o.g = o.g + (n - o.g) * k;
                o.b = o.b + (n - o.b) * k;
            }
            dst.at(x, y) = Traits<P>::store(o);
        }
    }
}

template <class P>
void DiffuseDissolveRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                           const DiffuseDissolveArgs& args) {
    const float p = args.progress < 0.f ? 0.f : (args.progress > 1.f ? 1.f : args.progress);
    const float q = 1.f - p;
    for (int y = 0; y < dst.h; ++y) {
        const float fy = (args.layer_y0 + (float)y + 0.5f) * args.inv_dsy;
        for (int x = 0; x < dst.w; ++x) {
            const float fx = (args.layer_x0 + (float)x + 0.5f) * args.inv_dsx;
            float oax, oay, obx, oby;
            DiffuseOffset(fx, fy, args.salt, &oax, &oay);
            DiffuseOffset(fx, fy, args.salt ^ 0x2C1B3C6Du, &obx, &oby);
            const int adx = (int)std::floor(oax * args.amount_x * p + 0.5f);
            const int ady = (int)std::floor(oay * args.amount_y * p + 0.5f);
            const int bdx = (int)std::floor(obx * args.amount_x * q + 0.5f);
            const int bdy = (int)std::floor(oby * args.amount_y * q + 0.5f);
            const F4 pa = SampleOr0(a, x + args.origin_ax + adx, y + args.origin_ay + ady);
            const F4 pb = SampleOr0(b, x + args.origin_bx + bdx, y + args.origin_by + bdy);
            dst.at(x, y) = Traits<P>::store(PremultMix(pa, pb, p));
        }
    }
}

namespace {

// One side of the tile scatter at flight fraction t (0 = in place).
template <class P>
F4 TileSide(const ConstView<P>& v, int x, int y, int ox, int oy, float t,
            const TileScatterArgs& args, uint32_t salt) {
    if (t <= 0.f) return SampleOr0(v, x + ox, y + oy);  // exact identity
    const float scale = 1.f - args.shrink * t;
    if (scale <= 1e-4f) return F4{};
    const float T = args.tile;
    const float half = 0.5f * T;
    const float pfx = (args.layer_x0 + (float)x + 0.5f) / args.dsx;
    const float pfy = (args.layer_y0 + (float)y + 0.5f) / args.dsy;
    const int ti = (int)std::floor(pfx / T);
    const int tj = (int)std::floor(pfy / T);
    const int reach = TileScatterReach(args.spread, t);
    const float travel = args.spread * T * t;
    float best_z = -1.f, sx = 0.f, sy = 0.f;
    for (int j = tj - reach; j <= tj + reach; ++j) {
        for (int i = ti - reach; i <= ti + reach; ++i) {
            const uint32_t ui = (uint32_t)i, uj = (uint32_t)j;
            const float dirx = Hash01(ui, uj, salt) * 2.f - 1.f;
            const float diry = Hash01(ui, uj, salt ^ 0x51ED2701u) * 2.f - 1.f;
            const float speed = 0.35f + 0.65f * Hash01(ui, uj, salt ^ 0x68E31DA4u);
            const float z = Hash01(ui, uj, salt ^ 0x1B56C4E9u);
            const float cx = ((float)i + 0.5f) * T;
            const float cy = ((float)j + 0.5f) * T;
            const float mx = cx + dirx * travel * speed;
            const float my = cy + diry * travel * speed;
            const float lx = (pfx - mx) / scale;
            const float ly = (pfy - my) / scale;
            if (lx >= -half && lx < half && ly >= -half && ly < half && z > best_z) {
                best_z = z;
                sx = cx + lx;
                sy = cy + ly;
            }
        }
    }
    if (best_z < 0.f) return F4{};
    const int ix = (int)std::floor(sx * args.dsx - args.layer_x0);
    const int iy = (int)std::floor(sy * args.dsy - args.layer_y0);
    return SampleOr0(v, ix + ox, iy + oy);
}

}  // namespace

template <class P>
void TileScatterRender(const ConstView<P>& a, const ConstView<P>& b, const View<P>& dst,
                       const TileScatterArgs& args) {
    const float p = args.progress < 0.f ? 0.f : (args.progress > 1.f ? 1.f : args.progress);
    const float m = p * p * (3.f - 2.f * p);
    for (int y = 0; y < dst.h; ++y) {
        for (int x = 0; x < dst.w; ++x) {
            const F4 pa = TileSide(a, x, y, args.origin_ax, args.origin_ay, p, args, args.salt);
            const F4 pb = TileSide(b, x, y, args.origin_bx, args.origin_by, 1.f - p, args,
                                   args.salt ^ 0x7F4A7C15u);
            dst.at(x, y) = Traits<P>::store(PremultMix(pa, pb, m));
        }
    }
}

#define MRD_X_INSTANCES(FN, ARGS)                                                          \
    template void FN<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const View<Px8>&,  \
                          const ARGS&);                                                    \
    template void FN<Px16>(const ConstView<Px16>&, const ConstView<Px16>&,                 \
                           const View<Px16>&, const ARGS&);                                \
    template void FN<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const View<PxF>&,  \
                          const ARGS&);
MRD_X_INSTANCES(LumaDissolveRender, LumaDissolveArgs)
MRD_X_INSTANCES(StaticDissolveRender, StaticDissolveArgs)
MRD_X_INSTANCES(DiffuseDissolveRender, DiffuseDissolveArgs)
MRD_X_INSTANCES(TileScatterRender, TileScatterArgs)
#undef MRD_X_INSTANCES

}  // namespace mrd
