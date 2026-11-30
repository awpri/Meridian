// mrd_core: the time engine (see mrd/timeops.h). The GPU mirror
// (core/kernels/mrd_time_device.h: MrdTimeInitPixel / MrdTimeStepPixel /
// MrdTimeFinalPixel) runs the same three stages, one Step pass per frame.
#include "mrd/timeops.h"

#include <cmath>
#include <vector>

#include "mrd/warp.h"

namespace mrd {
namespace {

inline float TLuma(const F4& c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

// Premultiplied, per-channel weighted: (r a w0, g a w1, b a w2, a w3) x k.
inline F4 TPremul(const F4& c, const float* w, float k) {
    return F4{c.r * c.a * w[0] * k, c.g * c.a * w[1] * k, c.b * c.a * w[2] * k, c.a * w[3] * k};
}

// Selector s(x) (sel_mode 1: map luma, 2: row) and a frame's hat weight.
template <class P>
float TSelect(const ConstView<P>& map, const TimeArgs& a, int x, int y, float ly) {
    if (a.sel_mode == 1) {
        const int mx = x + a.origin2_x, my = y + a.origin2_y;
        float l = 0.f;
        if (map.w > 0 && mx >= 0 && my >= 0 && mx < map.w && my < map.h) l = TLuma(Traits<P>::load(map.at(mx, my)));
        return a.sel_bias + a.sel_scale * l;
    }
    return a.sel_bias + a.sel_scale * (ly / a.lh);
}

inline float THat(float s, float sel) {
    const float d = s - sel;
    const float h = 1.f - (d < 0.f ? -d : d);
    return h > 0.f ? h : 0.f;
}

// The map's luma at (mx, my), indices clamped to the map (Hold); 0 without a map.
template <class P>
float TMapLuma(const ConstView<P>& map, int mx, int my) {
    if (map.w <= 0) return 0.f;
    mx = mx < 0 ? 0 : (mx >= map.w ? map.w - 1 : mx);
    my = my < 0 ? 0 : (my >= map.h ? map.h - 1 : my);
    return TLuma(Traits<P>::load(map.at(mx, my)));
}

template <class P>
F4 TFrame(const ConstView<P>& f, const TimeFrame& t, float lx, float ly, int x, int y, float gx, float gy) {
    if (f.w <= 0) return F4{};
    if (t.affine == 0) {
        const int fx = x + t.origin_x, fy = y + t.origin_y;
        if (fx < 0 || fy < 0 || fx >= f.w || fy >= f.h) return F4{};
        return Traits<P>::load(f.at(fx, fy));
    }
    float sx = t.m[0] * lx + t.m[1] * ly + t.m[2], sy = t.m[3] * lx + t.m[4] * ly + t.m[5];
    sx = sx + t.lens * gx;
    sy = sy + t.lens * gy;
    if (t.bub_n > 0 && t.bub != 0.f) {
        const float ir2 = 1.f / (t.bub_r * t.bub_r);
        for (int i = 0; i < t.bub_n; ++i) {
            const float dx = sx - t.bub_cx, dy = sy - t.bub_cy;
            const float u = 1.f - (dx * dx + dy * dy) * ir2;
            if (u > 0.f) {
                const float g = 1.f - t.bub * u * u;
                sx = t.bub_cx + dx * g;
                sy = t.bub_cy + dy * g;
            }
        }
    }
    return WarpSample(f, sx - t.world_x0, sy - t.world_y0, WarpEdge::Transparent);
}

template <class P>
F4 TimePixel(const ConstView<P>& cur, const ConstView<P>* frames, const ConstView<P>& map, const TimeArgs& a,
             int x, int y, const ConstView<PxF>* flow) {
    const int cx = x + a.origin_x, cy = y + a.origin_y;
    const F4 C = (cx >= 0 && cy >= 0 && cx < cur.w && cy < cur.h) ? Traits<P>::load(cur.at(cx, cy)) : F4{};
    const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
    const float s = a.sel_mode != 0 ? TSelect(map, a, x, y, ly) : 0.f;
    // Init.
    F4 acc{};
    if (a.op == kToNearest) {
        acc = C;
    } else if (a.op != kToDiff) {
        const float one[4] = {1.f, 1.f, 1.f, 1.f};
        acc = TPremul(C, one, a.cur_w * (a.sel_mode != 0 ? THat(s, 0.f) : 1.f));
    }
    // Steps.
    float gx = 0.f, gy = 0.f;
    if (a.lens_on == 1) {
        const int mx = x + a.origin2_x, my = y + a.origin2_y;
        gx = 0.5f * (TMapLuma(map, mx + 1, my) - TMapLuma(map, mx - 1, my));
        gy = 0.5f * (TMapLuma(map, mx, my + 1) - TMapLuma(map, mx, my - 1));
    } else if (a.lens_on == 2 && flow && x < flow->w && y < flow->h) {
        const F4 v = Traits<PxF>::load(flow->at(x, y));
        gx = v.r;
        gy = v.g;
    }
    for (int k = 0; k < a.n; ++k) {
        const TimeFrame& t = a.f[k];
        const F4 F = TFrame(frames[k], t, lx, ly, x, y, gx, gy);
        const float hk = a.sel_mode != 0 ? THat(s, t.sel) : 1.f;
        if (a.op == kToNearest) {
            const float fr = F.r - a.tint[0], fg = F.g - a.tint[1], fb = F.b - a.tint[2];
            const float ar = acc.r - a.tint[0], ag = acc.g - a.tint[1], ab = acc.b - a.tint[2];
            const float df = F.a > 0.f ? fr * fr + fg * fg + fb * fb : 1e30f;
            const float da = acc.a > 0.f ? ar * ar + ag * ag + ab * ab : 1e30f;
            if (df < da) acc = F;
            continue;
        }
        if (a.op == kToDiff) {
            const float d = TLuma(F) - TLuma(C);
            const float v = (d < 0.f ? -d : d) * t.w[0] * hk;
            acc.r = acc.r > v ? acc.r : v;
            continue;
        }
        float hb = hk;
        if (a.op == kToBilateral) {
            const float sg = a.thr > 1e-4f ? a.thr : 1e-4f;
            const float q = (TLuma(F) - TLuma(C)) / sg;
            hb = hk * std::exp(-q * q);
        }
        const F4 p = TPremul(F, t.w, hb);
        if (a.op == kToScreen) {
            acc = F4{acc.r + p.r - acc.r * p.r, acc.g + p.g - acc.g * p.g, acc.b + p.b - acc.b * p.b,
                     acc.a + p.a - acc.a * p.a};
        } else if (a.op == kToMax) {
            acc = F4{acc.r > p.r ? acc.r : p.r, acc.g > p.g ? acc.g : p.g, acc.b > p.b ? acc.b : p.b,
                     acc.a > p.a ? acc.a : p.a};
        } else if (a.op == kToBehind) {
            const float q = 1.f - (acc.a < 1.f ? acc.a : 1.f);
            acc = F4{acc.r + p.r * q, acc.g + p.g * q, acc.b + p.b * q, acc.a + p.a * q};
        } else {
            acc = F4{acc.r + p.r, acc.g + p.g, acc.b + p.b, acc.a + p.a};
        }
    }
    // Final.
    F4 o;
    if (a.op == kToNearest) {
        o = acc;
    } else if (a.op == kToDiff) {
        float t = (acc.r - a.thr) / (a.soft > 1e-6f ? a.soft : 1e-6f);
        t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
        const float m = t * t * (3.f - 2.f * t);
        if (a.out_mode == 1) {
            o = F4{C.r + (a.tint[0] - C.r) * m, C.g + (a.tint[1] - C.g) * m, C.b + (a.tint[2] - C.b) * m, C.a};
        } else if (a.out_mode == 2) {
            o = F4{C.r, C.g, C.b, C.a * m};
        } else {
            o = F4{m, m, m, 1.f};
        }
    } else if (a.op == kToBilateral) {
        if (acc.a > 1e-9f) {
            const float inv = 1.f / acc.a;
            o = F4{acc.r * inv, acc.g * inv, acc.b * inv, C.a};
        } else {
            o = C;
        }
    } else {
        const float k = a.op == kToSum ? a.norm : 1.f;
        const float al = acc.a * k;
        if (al > 1e-9f) {
            const float inv = 1.f / al;
            o = F4{acc.r * k * inv, acc.g * k * inv, acc.b * k * inv, al < 1.f ? al : 1.f};
        } else {
            o = F4{};
        }
    }
    return F4{C.r + (o.r - C.r) * a.mix, C.g + (o.g - C.g) * a.mix, C.b + (o.b - C.b) * a.mix,
              C.a + (o.a - C.a) * a.mix};
}

}  // namespace

template <class P>
void TimeRender(const ConstView<P>& cur, const ConstView<P>* frames, const ConstView<P>& map, const View<P>& dst,
                const TimeArgs& args, const ConstView<PxF>* flow) {
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x)
            dst.at(x, y) = Traits<P>::store(TimePixel(cur, frames, map, args, x, y, flow));
}

template void TimeRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>*, const ConstView<Px8>&, const View<Px8>&,
                              const TimeArgs&, const ConstView<PxF>*);
template void TimeRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>*, const ConstView<Px16>&,
                               const View<Px16>&, const TimeArgs&, const ConstView<PxF>*);
template void TimeRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>*, const ConstView<PxF>&, const View<PxF>&,
                              const TimeArgs&, const ConstView<PxF>*);

template <class P>
F4 TimeCellMean(const ConstView<P>& v, float wx0, float wy0, int i, int j, const TimeGainArgs& a,
                const ConstView<P>& matte, float mx0, float my0) {
    float r = 0.f, g = 0.f, b = 0.f, al = 0.f;
    if (v.w > 0) {
        const float cw = a.lw / (float)a.gx, ch = a.lh / (float)a.gy;
        for (int sy = 0; sy < 8; ++sy) {
            const float py = ((float)j + ((float)sy + 0.5f) * 0.125f) * ch;
            const int ty = (int)std::floor(py - wy0);
            for (int sx = 0; sx < 8; ++sx) {
                const float px = ((float)i + ((float)sx + 0.5f) * 0.125f) * cw;
                const int tx = (int)std::floor(px - wx0);
                if (tx < 0 || ty < 0 || tx >= v.w || ty >= v.h) continue;
                const F4 c = Traits<P>::load(v.at(tx, ty));
                float wm = 1.f;
                if (a.matte_mode != 0) {
                    const int mtx = (int)std::floor(px - mx0), mty = (int)std::floor(py - my0);
                    F4 m = F4{};
                    if (mtx >= 0 && mty >= 0 && mtx < matte.w && mty < matte.h) m = Traits<P>::load(matte.at(mtx, mty));
                    wm = a.matte_mode == 2 ? m.a : (0.2126f * m.r + 0.7152f * m.g + 0.0722f * m.b) * m.a;
                    wm = wm < 0.f ? 0.f : (wm > 1.f ? 1.f : wm);
                }
                r += wm * c.r * c.a;
                g += wm * c.g * c.a;
                b += wm * c.b * c.a;
                al += wm * c.a;
            }
        }
    }
    const float k = 1.f / 64.f;
    return F4{r * k, g * k, b * k, al * k};
}

namespace {

// Bilinear between cell centers (clamped at the borders) of a gx x gy grid.
F4 TGridAt(const F4* grid, const TimeGainArgs& a, float lx, float ly) {
    const float u = lx / (a.lw / (float)a.gx) - 0.5f, v = ly / (a.lh / (float)a.gy) - 0.5f;
    float uf = std::floor(u), vf = std::floor(v);
    float fu = u - uf, fv = v - vf;
    int i0 = (int)uf, j0 = (int)vf;
    int i1 = i0 + 1, j1 = j0 + 1;
    i0 = i0 < 0 ? 0 : (i0 > a.gx - 1 ? a.gx - 1 : i0);
    i1 = i1 < 0 ? 0 : (i1 > a.gx - 1 ? a.gx - 1 : i1);
    j0 = j0 < 0 ? 0 : (j0 > a.gy - 1 ? a.gy - 1 : j0);
    j1 = j1 < 0 ? 0 : (j1 > a.gy - 1 ? a.gy - 1 : j1);
    fu = fu < 0.f ? 0.f : (fu > 1.f ? 1.f : fu);
    fv = fv < 0.f ? 0.f : (fv > 1.f ? 1.f : fv);
    const F4 c00 = grid[j0 * a.gx + i0], c10 = grid[j0 * a.gx + i1];
    const F4 c01 = grid[j1 * a.gx + i0], c11 = grid[j1 * a.gx + i1];
    const float w00 = (1.f - fu) * (1.f - fv), w10 = fu * (1.f - fv), w01 = (1.f - fu) * fv, w11 = fu * fv;
    return F4{c00.r * w00 + c10.r * w10 + c01.r * w01 + c11.r * w11, c00.g * w00 + c10.g * w10 + c01.g * w01 + c11.g * w11,
              c00.b * w00 + c10.b * w10 + c01.b * w01 + c11.b * w11, c00.a * w00 + c10.a * w10 + c01.a * w01 + c11.a * w11};
}

}  // namespace

template <class P>
void TimeGainRender(const ConstView<P>& cur, const ConstView<P>* frames, const ConstView<P>& map, const View<P>& dst,
                    const TimeGainArgs& a, const ConstView<P>& matte, const ConstView<P>* frame_mattes) {
    const int nc = a.gx * a.gy;
    std::vector<F4> ref((size_t)nc), cg((size_t)nc);
    const float cx0 = a.layer_x0 - (float)a.origin_x, cy0 = a.layer_y0 - (float)a.origin_y;
    const float mx0 = a.layer_x0 - (float)a.matte_x, my0 = a.layer_y0 - (float)a.matte_y;
    for (int j = 0; j < a.gy; ++j)
        for (int i = 0; i < a.gx; ++i) {
            const int q = j * a.gx + i;
            const F4 cm = TimeCellMean(cur, cx0, cy0, i, j, a, matte, mx0, my0);
            cg[(size_t)q] = cm;
            F4 r;
            if (a.ref_map != 0) {
                r = TimeCellMean(map, a.layer_x0 - (float)a.origin2_x, a.layer_y0 - (float)a.origin2_y, i, j, a, matte, mx0,
                                 my0);
            } else {
                r = F4{cm.r * a.cur_w, cm.g * a.cur_w, cm.b * a.cur_w, cm.a * a.cur_w};
                for (int k = 0; k < a.n; ++k) {
                    // A moving matte: frame k weighted by its own matte (empty: the frame drops out).
                    const bool own = a.frame_mattes != 0 && frame_mattes;
                    const F4 m = TimeCellMean(frames[k], a.layer_x0 - (float)a.f_origin_x[k],
                                              a.layer_y0 - (float)a.f_origin_y[k], i, j, a,
                                              own ? frame_mattes[k] : matte,
                                              own ? a.layer_x0 - (float)a.fm_x[k] : mx0,
                                              own ? a.layer_y0 - (float)a.fm_y[k] : my0);
                    r = F4{r.r + m.r, r.g + m.g, r.b + m.b, r.a + m.a};
                }
                r = F4{r.r * a.norm, r.g * a.norm, r.b * a.norm, r.a * a.norm};
            }
            ref[(size_t)q] = r;
        }
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const int sx = x + a.origin_x, sy = y + a.origin_y;
            const F4 C = (sx >= 0 && sy >= 0 && sx < cur.w && sy < cur.h) ? Traits<P>::load(cur.at(sx, sy)) : F4{};
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const F4 rm = TGridAt(ref.data(), a, lx, ly), cm = TGridAt(cg.data(), a, lx, ly);
            float g[3] = {1.f, 1.f, 1.f};
            if (rm.a > 1e-6f && cm.a > 1e-6f) {
                const float rr = rm.r / rm.a, rg = rm.g / rm.a, rb = rm.b / rm.a;
                const float cr = cm.r / cm.a, cgg = cm.g / cm.a, cb = cm.b / cm.a;
                if (a.per_channel != 0) {
                    g[0] = cr > 1e-4f ? rr / cr : 1.f;
                    g[1] = cgg > 1e-4f ? rg / cgg : 1.f;
                    g[2] = cb > 1e-4f ? rb / cb : 1.f;
                } else {
                    const float lr = 0.2126f * rr + 0.7152f * rg + 0.0722f * rb;
                    const float lc = 0.2126f * cr + 0.7152f * cgg + 0.0722f * cb;
                    const float gg = lc > 1e-4f ? lr / lc : 1.f;
                    g[0] = gg;
                    g[1] = gg;
                    g[2] = gg;
                }
            }
            for (int q = 0; q < 3; ++q) {
                g[q] = g[q] < a.gmin ? a.gmin : (g[q] > a.gmax ? a.gmax : g[q]);
                g[q] = 1.f + (g[q] - 1.f) * a.strength;
            }
            dst.at(x, y) = Traits<P>::store(F4{C.r * g[0], C.g * g[1], C.b * g[2], C.a});
        }
}

template F4 TimeCellMean<Px8>(const ConstView<Px8>&, float, float, int, int, const TimeGainArgs&,
                              const ConstView<Px8>&, float, float);
template F4 TimeCellMean<Px16>(const ConstView<Px16>&, float, float, int, int, const TimeGainArgs&,
                               const ConstView<Px16>&, float, float);
template F4 TimeCellMean<PxF>(const ConstView<PxF>&, float, float, int, int, const TimeGainArgs&,
                              const ConstView<PxF>&, float, float);
template void TimeGainRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>*, const ConstView<Px8>&,
                                  const View<Px8>&, const TimeGainArgs&, const ConstView<Px8>&,
                                  const ConstView<Px8>*);
template void TimeGainRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>*, const ConstView<Px16>&,
                                   const View<Px16>&, const TimeGainArgs&, const ConstView<Px16>&,
                                  const ConstView<Px16>*);
template void TimeGainRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>*, const ConstView<PxF>&,
                                  const View<PxF>&, const TimeGainArgs&, const ConstView<PxF>&,
                                  const ConstView<PxF>*);

}  // namespace mrd
