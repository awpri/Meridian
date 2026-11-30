// mrd_core: the neural depth backend's maths (mrd/depth_net.h).
#include "mrd/depth_net.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mrd {
namespace {

constexpr int kRangeBins = 2048;
constexpr float kMinAlpha = 0.05f;  // cells under this are transparent: they show the network mid-gray and set no range

inline float Clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
inline float ClampTo(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// A bilinear tap at continuous cell coordinates (cell centers at integers), edges repeated.
struct Tap {
    int i0, i1;
    float t;
};
inline Tap TapOf(float g, int n) {
    g = ClampTo(g, 0.f, (float)(n - 1));
    int i0 = (int)std::floor(g);
    if (i0 > n - 2) i0 = n - 2 < 0 ? 0 : n - 2;
    Tap t;
    t.i0 = i0;
    t.i1 = i0 + 1 < n ? i0 + 1 : i0;
    t.t = g - (float)i0;
    if (t.i1 == t.i0) t.t = 0.f;
    return t;
}

// The same with the grid mirrored across its edges (reflection about the outer edge of the first / last cell, repeating with
// period 2 n): the picture continues past its border instead of streaking.
inline Tap TapMirror(float g, int n) {
    if (n <= 1) return TapOf(0.f, n);
    const float period = 2.f * (float)n;
    float u = std::fmod(g + 0.5f, period);
    if (u < 0.f) u += period;
    if (u > (float)n) u = period - u;
    return TapOf(u - 0.5f, n);
}

}  // namespace

NetLayout NetLayoutFor(int wc, int hc, int aspect) {
    wc = wc < 1 ? 1 : wc;
    hc = hc < 1 ? 1 : hc;
    NetLayout l;
    if (aspect == kNetStretch) {
        l.sx = (float)kNetW / (float)wc;
        l.sy = (float)kNetH / (float)hc;
        return l;
    }
    const float s = std::min((float)kNetW / (float)wc, (float)kNetH / (float)hc);
    l.mirror_x = aspect == kNetFitMirror || (aspect == kNetFitAuto && (float)wc * (float)kNetH < (float)hc * (float)kNetW);
    l.mirror_y = aspect == kNetFitMirror;
    l.sx = l.sy = s;
    l.ox = 0.5f * ((float)kNetW - (float)wc * s);
    l.oy = 0.5f * ((float)kNetH - (float)hc * s);
    return l;
}

void NetPack(const PxF* cells, int wc, int hc, const NetLayout& lay, std::uint8_t* bgra) {
    // Straight color over mid-gray by the cell's alpha, per cell once.
    std::vector<float> rgb((size_t)wc * hc * 3);
    for (size_t q = 0; q < (size_t)wc * hc; ++q) {
        const float al = Clamp01(cells[q].alpha);
        rgb[3 * q + 0] = Clamp01(cells[q].red) * al + 0.5f * (1.f - al);
        rgb[3 * q + 1] = Clamp01(cells[q].green) * al + 0.5f * (1.f - al);
        rgb[3 * q + 2] = Clamp01(cells[q].blue) * al + 0.5f * (1.f - al);
    }
    std::vector<Tap> tx((size_t)kNetW);
    for (int X = 0; X < kNetW; ++X) {
        const float g = ((float)X + 0.5f - lay.ox) / lay.sx - 0.5f;
        tx[(size_t)X] = lay.mirror_x ? TapMirror(g, wc) : TapOf(g, wc);
    }
    for (int Y = 0; Y < kNetH; ++Y) {
        const float gy = ((float)Y + 0.5f - lay.oy) / lay.sy - 0.5f;
        const Tap ty = lay.mirror_y ? TapMirror(gy, hc) : TapOf(gy, hc);
        std::uint8_t* row = bgra + (size_t)Y * kNetW * 4;
        for (int X = 0; X < kNetW; ++X) {
            const Tap& t = tx[(size_t)X];
            float c[3];
            for (int k = 0; k < 3; ++k) {
                const float a = rgb[3 * ((size_t)ty.i0 * wc + t.i0) + k], b = rgb[3 * ((size_t)ty.i0 * wc + t.i1) + k];
                const float cc = rgb[3 * ((size_t)ty.i1 * wc + t.i0) + k], d = rgb[3 * ((size_t)ty.i1 * wc + t.i1) + k];
                c[k] = (1.f - ty.t) * ((1.f - t.t) * a + t.t * b) + ty.t * ((1.f - t.t) * cc + t.t * d);
            }
            std::uint8_t* p = row + (size_t)X * 4;
            p[0] = (std::uint8_t)(Clamp01(c[2]) * 255.f + 0.5f);  // B
            p[1] = (std::uint8_t)(Clamp01(c[1]) * 255.f + 0.5f);  // G
            p[2] = (std::uint8_t)(Clamp01(c[0]) * 255.f + 0.5f);  // R
            p[3] = 255;
        }
    }
}

void NetUnpack(const float* d, int wc, int hc, const NetLayout& lay, float* out) {
    std::vector<Tap> tx((size_t)wc);
    for (int i = 0; i < wc; ++i) tx[(size_t)i] = TapOf(lay.ox + ((float)i + 0.5f) * lay.sx - 0.5f, kNetW);
    for (int j = 0; j < hc; ++j) {
        const Tap ty = TapOf(lay.oy + ((float)j + 0.5f) * lay.sy - 0.5f, kNetH);
        for (int i = 0; i < wc; ++i) {
            const Tap& t = tx[(size_t)i];
            const float a = d[(size_t)ty.i0 * kNetW + t.i0], b = d[(size_t)ty.i0 * kNetW + t.i1];
            const float c = d[(size_t)ty.i1 * kNetW + t.i0], e = d[(size_t)ty.i1 * kNetW + t.i1];
            out[(size_t)j * wc + i] = (1.f - ty.t) * ((1.f - t.t) * a + t.t * b) + ty.t * ((1.f - t.t) * c + t.t * e);
        }
    }
}

NetRange NetRangeOf(const float* v, const std::uint8_t* include, std::size_t n, float lo_pct, float hi_pct) {
    NetRange r;
    float mn = 0.f, mx = 0.f;
    std::size_t cnt = 0;
    for (std::size_t q = 0; q < n; ++q) {
        if (include && !include[q]) continue;
        if (!std::isfinite(v[q])) continue;
        if (cnt == 0) {
            mn = mx = v[q];
        } else {
            mn = std::min(mn, v[q]);
            mx = std::max(mx, v[q]);
        }
        ++cnt;
    }
    if (cnt == 0) return r;
    r.lo = mn;
    r.hi = mx;
    if (!(mx > mn)) return r;
    // Two levels of integer histograms: the span in 2048 bins, then the bin that holds the quantile in 2048 more, so an
    // outlier that stretches the span still leaves the quantile resolved to span / 2048^2.
    const float inv = (float)kRangeBins / (mx - mn);
    auto coord = [&](float x) {
        const float t = (x - mn) * inv;
        return t < 0.f ? 0.f : (t > (float)kRangeBins ? (float)kRangeBins : t);
    };
    std::vector<int> hist(kRangeBins, 0);
    for (std::size_t q = 0; q < n; ++q) {
        if (include && !include[q]) continue;
        if (!std::isfinite(v[q])) continue;
        const int b = std::min((int)coord(v[q]), kRangeBins - 1);
        ++hist[(size_t)b];
    }
    auto quantile = [&](float qf) {
        const double target = (double)ClampTo(qf, 0.f, 1.f) * (double)cnt;
        double cum = 0.0;
        int bin = kRangeBins - 1;
        for (int b = 0; b < kRangeBins; ++b) {
            const double next = cum + (double)hist[(size_t)b];
            if (next >= target && hist[(size_t)b] > 0) {
                bin = b;
                break;
            }
            cum = next;
        }
        std::vector<int> sub(kRangeBins, 0);
        for (std::size_t q = 0; q < n; ++q) {
            if (include && !include[q]) continue;
            if (!std::isfinite(v[q])) continue;
            const float t = coord(v[q]);
            if (std::min((int)t, kRangeBins - 1) != bin) continue;
            const float fr = t - (float)bin;
            ++sub[(size_t)std::min((int)(fr * (float)kRangeBins), kRangeBins - 1)];
        }
        const double inside = target - cum;  // how far into the bin's own count the quantile lies
        double c2 = 0.0;
        double pos = 1.0;  // within the bin, 0..1
        for (int b = 0; b < kRangeBins; ++b) {
            const double next = c2 + (double)sub[(size_t)b];
            if (next >= inside && sub[(size_t)b] > 0) {
                const double f = (inside - c2) / (double)sub[(size_t)b];
                pos = ((double)b + (double)ClampTo((float)f, 0.f, 1.f)) / (double)kRangeBins;
                break;
            }
            c2 = next;
        }
        return mn + (float)(((double)bin + pos) / (double)inv);
    };
    r.lo = quantile(lo_pct);
    r.hi = quantile(hi_pct);
    return r;
}

NeuralDepthBackend::NeuralDepthBackend(const DepthNet* net, const NeuralOptions& opt)
    : net_(net), opt_(opt), classical_(MakeClassicalDepthBackend()) {}

void NeuralDepthBackend::EstimateWork(const DepthArgs& a, DepthWork& w) const {
    const DepthGrid& g = w.grid;
    const int wc = g.wc, hc = g.hc;
    const std::size_t nc = (std::size_t)wc * hc;
    if (!net_ || !net_->Ready() || w.cur < 0 || w.cur >= w.n || w.A[w.cur].size() != nc) {
        classical_->EstimateWork(a, w);
        w.estimator = 2;
        return;
    }
    const NetLayout lay = NetLayoutFor(wc, hc, opt_.aspect);
    std::vector<std::uint8_t> in((size_t)kNetW * kNetH * 4);
    std::vector<float> d((size_t)kNetW * kNetH);
    std::vector<float> num(nc, 0.f), den(nc, 0.f);
    const PxF* c0 = w.A[w.cur].data();

    // The frames to predict: every present frame of the window (per_frame) or the stabilized centre frame alone.
    struct Pred {
        int k;
        std::vector<float> d;
        std::vector<std::uint8_t> valid;
        NetRange range;
        float tk;
    };
    std::vector<Pred> preds;
    for (int k = 0; k < w.n; ++k) {
        const bool stab = !opt_.per_frame;
        if (stab ? k != w.cur : (!w.present[k] || (k != w.cur && !(a.tw[k] > 0.f)))) continue;
        const std::vector<PxF>& cells = stab ? w.SA : w.A[k];
        if (cells.size() != nc) continue;
        NetPack(cells.data(), wc, hc, lay, in.data());
        if (!net_->Predict(in.data(), d.data())) {
            if (k == w.cur) {  // the centre frame is the one that must come out
                classical_->EstimateWork(a, w);
                w.estimator = 2;
                return;
            }
            continue;
        }
        Pred p;
        p.k = k;
        p.d.resize(nc);
        NetUnpack(d.data(), wc, hc, lay, p.d.data());
        p.valid.resize(nc);
        for (std::size_t q = 0; q < nc; ++q) p.valid[q] = cells[q].alpha > kMinAlpha ? 1 : 0;
        p.range = NetRangeOf(p.d.data(), p.valid.data(), nc, opt_.lo_pct, opt_.hi_pct);
        p.tk = k == w.cur ? (a.tw[k] > 0.f ? a.tw[k] : 1.f) : a.tw[k];
        preds.push_back(std::move(p));
    }
    for (const Pred& p : preds) {
        const std::vector<PxF>& cells = !opt_.per_frame ? w.SA : w.A[p.k];
        for (std::size_t q = 0; q < nc; ++q) {
            float wt = p.tk;
            if (opt_.per_frame && p.k != w.cur) wt *= DepthTemporalGate(cells[q], c0[q], a.tsigma);
            num[q] += wt * NetNormalize(p.d[q], p.range);
            den[q] += wt;
        }
    }
    w.near.assign(nc, 0.5f);
    for (std::size_t q = 0; q < nc; ++q)
        if (den[q] > 0.f) w.near[q] = num[q] / den[q];
    w.estimator = 1;
}

}  // namespace mrd
