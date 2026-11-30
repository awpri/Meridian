// mrd_core: the Stabilize analysis' path solve (see mrd/stabsolve.h).
#include "mrd/stabsolve.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace mrd {

// ------------------------------------------------------------------ banded Cholesky

StabBandSolver::StabBandSolver(int unknowns, int half_bandwidth)
    : u_(unknowns < 0 ? 0 : unknowns),
      hb_(half_bandwidth < 0 ? 0 : half_bandwidth),
      ab_((size_t)(hb_ + 1) * (size_t)(u_ < 0 ? 0 : u_), 0.0) {}

void StabBandSolver::Add(int i, int j, double v) {
    if (i < 0 || j < i || j >= u_ || j - i > hb_) return;
    ab_[(size_t)i * (size_t)(hb_ + 1) + (size_t)(j - i)] += v;
}

bool StabBandSolver::Solve(std::vector<double>* rhs) {
    const size_t stride = (size_t)hb_ + 1;
    auto U = [&](int i, int j) -> double& { return ab_[(size_t)i * stride + (size_t)(j - i)]; };
    // A = U^T U, U upper triangular with the same band.
    for (int i = 0; i < u_; ++i) {
        const int jmax = std::min(u_ - 1, i + hb_);
        for (int j = i; j <= jmax; ++j) {
            double s = U(i, j);
            for (int k = std::max(0, j - hb_); k < i; ++k) s -= U(k, i) * U(k, j);
            if (j == i) {
                if (!(s > 0.0) || !std::isfinite(s)) return false;
                U(i, i) = std::sqrt(s);
            } else {
                U(i, j) = s / U(i, i);
            }
        }
    }
    std::vector<double>& b = *rhs;
    for (int i = 0; i < u_; ++i) {  // U^T y = b
        double s = b[(size_t)i];
        for (int k = std::max(0, i - hb_); k < i; ++k) s -= U(k, i) * b[(size_t)k];
        b[(size_t)i] = s / U(i, i);
    }
    for (int i = u_ - 1; i >= 0; --i) {  // U x = y
        double s = b[(size_t)i];
        const int jmax = std::min(u_ - 1, i + hb_);
        for (int j = i + 1; j <= jmax; ++j) s -= U(i, j) * b[(size_t)j];
        b[(size_t)i] = s / U(i, i);
    }
    return true;
}

// ------------------------------------------------------------------ the information floor

void StabInfoFloor(double jxx, double jxy, double jyy, double sigma_floor, double* oxx, double* oxy, double* oyy) {
    const double f2 = sigma_floor * sigma_floor;
    const double mid = 0.5 * (jxx + jyy), dif = 0.5 * (jxx - jyy);
    const double rad = std::sqrt(dif * dif + jxy * jxy);
    double l1 = mid + rad, l2 = mid - rad;
    l1 = l1 > 0.0 ? l1 : 0.0;
    l2 = l2 > 0.0 ? l2 : 0.0;
    const double e1 = l1 / (1.0 + l1 * f2), e2 = l2 / (1.0 + l2 * f2);
    const double th = 0.5 * std::atan2(2.0 * jxy, jxx - jyy);  // the major axis
    const double c = std::cos(th), s = std::sin(th);
    *oxx = e1 * c * c + e2 * s * s;
    *oyy = e1 * s * s + e2 * c * c;
    *oxy = (e1 - e2) * c * s;
}

namespace {

constexpr double kReg = 1e-6;       // the prior between consecutive frames, relative to the largest weight
constexpr double kTukey2 = 16.0;
constexpr double kCauchy2 = 9.0;    // Cauchy scale^2 on the Mahalanobis residual: a pair 3 sigma out counts 1/2

struct Meas {  // a pair in the solve's working form
    int f = 0, g = 0;
    double wxx = 0.0, wxy = 0.0, wyy = 0.0;  // information (possibly turned to the common frame)
    double rx = 0.0, ry = 0.0;               // the measured difference v_g - v_f
};

// Solves the translations v (2 per frame) for the given robust weights; frame 0 is pinned to 0.
bool SolveTranslations(int n, const std::vector<Meas>& M, const std::vector<double>& psi, int span,
                       std::vector<double>* v) {
    const int hb = 2 * span + 1;
    StabBandSolver S(2 * n, hb);
    std::vector<double> rhs((size_t)2 * n, 0.0);
    double tmax = 0.0;
    for (size_t j = 0; j < M.size(); ++j) {
        const Meas& m = M[j];
        const double w = psi[j];
        const double a = w * m.wxx, b = w * m.wxy, c = w * m.wyy;
        tmax = std::max(tmax, a + c);
        const int f = 2 * m.f, g = 2 * m.g;
        S.Add(f, f, a);
        S.Add(f, f + 1, b);
        S.Add(f + 1, f + 1, c);
        S.Add(g, g, a);
        S.Add(g, g + 1, b);
        S.Add(g + 1, g + 1, c);
        S.Add(f, g, -a);
        S.Add(f, g + 1, -b);
        S.Add(f + 1, g, -b);
        S.Add(f + 1, g + 1, -c);
        const double bx = a * m.rx + b * m.ry, by = b * m.rx + c * m.ry;
        rhs[(size_t)g] += bx;
        rhs[(size_t)g + 1] += by;
        rhs[(size_t)f] -= bx;
        rhs[(size_t)f + 1] -= by;
    }
    const double reg = kReg * (tmax > 0.0 ? tmax : 1.0);
    for (int i = 0; i + 1 < n; ++i) {  // the weak prior between consecutive frames
        const int f = 2 * i, g = 2 * (i + 1);
        S.Add(f, f, reg);
        S.Add(f + 1, f + 1, reg);
        S.Add(g, g, reg);
        S.Add(g + 1, g + 1, reg);
        S.Add(f, g, -reg);
        S.Add(f + 1, g + 1, -reg);
    }
    const double big = 1e7 * ((tmax + reg) * (double)(2 * span + 2) + 1.0);  // pins frame 0
    S.Add(0, 0, big);
    S.Add(1, 1, big);
    if (!S.Solve(&rhs)) return false;
    const double x0 = rhs[0], y0 = rhs[1];  // the pin is a large weight, not an equation: take frame 0 off exactly
    for (int i = 0; i < n; ++i) {
        rhs[(size_t)2 * i] -= x0;
        rhs[(size_t)2 * i + 1] -= y0;
    }
    *v = std::move(rhs);
    return true;
}

// The same for one scalar per frame (a log-turn or log-scale), weights w (already x psi).
bool SolveScalars(int n, const std::vector<int>& F, const std::vector<int>& G, const std::vector<double>& w,
                  const std::vector<double>& r, double wmax, int span, std::vector<double>* x) {
    StabBandSolver S(n, span);
    std::vector<double> rhs((size_t)n, 0.0);
    for (size_t j = 0; j < F.size(); ++j) {
        const int f = F[j], g = G[j];
        S.Add(f, f, w[j]);
        S.Add(g, g, w[j]);
        S.Add(f, g, -w[j]);
        rhs[(size_t)g] += w[j] * r[j];
        rhs[(size_t)f] -= w[j] * r[j];
    }
    const double reg = kReg * (wmax > 0.0 ? wmax : 1.0);
    for (int i = 0; i + 1 < n; ++i) {
        S.Add(i, i, reg);
        S.Add(i + 1, i + 1, reg);
        S.Add(i, i + 1, -reg);
    }
    S.Add(0, 0, 1e7 * ((wmax + reg) * (double)(span + 1) + 1.0));
    if (!S.Solve(&rhs)) return false;
    const double x0 = rhs[0];
    for (int i = 0; i < n; ++i) rhs[(size_t)i] -= x0;
    *x = std::move(rhs);
    return true;
}

}  // namespace

void StabSolvePath(int n, const StabPair* pairs, size_t np, int motion, std::vector<StabPose>* out,
                   StabSolveStats* stats) {
    out->assign(n > 0 ? (size_t)n : 0, StabPose());
    if (stats) *stats = StabSolveStats();
    if (n < 2) return;
    // The usable pairs and the largest stride.
    std::vector<size_t> use;
    int span = 1;
    for (size_t j = 0; j < np; ++j) {
        const StabPair& p = pairs[j];
        if (p.f < 0 || p.g >= n || p.f >= p.g) continue;
        if (!std::isfinite(p.dx) || !std::isfinite(p.dy) || !std::isfinite(p.jxx) || !std::isfinite(p.jxy) ||
            !std::isfinite(p.jyy) || !(p.jxx >= 0.0) || !(p.jyy >= 0.0))
            continue;
        use.push_back(j);
        span = std::max(span, p.g - p.f);
    }
    const size_t m = use.size();
    std::vector<Meas> M(m);
    for (size_t k = 0; k < m; ++k) {
        const StabPair& p = pairs[use[k]];
        M[k].f = p.f;
        M[k].g = p.g;
        M[k].wxx = p.jxx;
        M[k].wxy = p.jxy;
        M[k].wyy = p.jyy;
        M[k].rx = p.dx;
        M[k].ry = p.dy;
    }
    std::vector<double> psi(m, 1.0), v;
    std::vector<double> sl(static_cast<size_t>(n), 0.0), st(static_cast<size_t>(n), 0.0);  // log |s|, arg s per frame
    const bool turns = motion == 2;

    auto residual2 = [&](size_t k, const std::vector<double>& vv, double* rsq, double* mah) {
        const Meas& q = M[k];
        const double ex = (vv[2 * (size_t)q.g] - vv[2 * (size_t)q.f]) - q.rx;
        const double ey = (vv[2 * (size_t)q.g + 1] - vv[2 * (size_t)q.f + 1]) - q.ry;
        *rsq = ex * ex + ey * ey;
        *mah = q.wxx * ex * ex + 2.0 * q.wxy * ex * ey + q.wyy * ey * ey;
    };
    // The error scale of the measurements, taken from their own scatter: after the first solve the median (weighted by
    // information) of the Mahalanobis residuals of a correct model is that of a chi-squared with 2 degrees of freedom,
    // 1.386; footage whose matches scatter more than their information says (smooth, noisy, a rolling shutter) inflates
    // every pair's variance by the ratio, so the robust weights below judge a pair against what this footage achieves,
    // not against the information alone.
    double scale2 = 1.0;
    auto estimate_scale = [&]() {
        std::vector<std::pair<double, double>> mw;  // (m^2, information)
        for (size_t k = 0; k < m; ++k) {
            double r2, mah;
            residual2(k, v, &r2, &mah);
            const double info = M[k].wxx + M[k].wyy;
            if (info > 1e-9) mw.emplace_back(mah, info);
        }
        if (mw.empty()) return;
        std::sort(mw.begin(), mw.end());
        double total = 0.0;
        for (const auto& e : mw) total += e.second;
        double acc = 0.0, med = mw.back().first;
        for (const auto& e : mw) {
            acc += e.second;
            if (acc >= 0.5 * total) {
                med = e.first;
                break;
            }
        }
        // m^2 was computed against the information as it stood, i.e. with the previous scale (psi included on the next pass)
        scale2 = std::min(100.0, std::max(0.1, scale2 * med / 1.386));
    };
    auto irls = [&](int iterations, bool rescale) -> bool {
        for (int it = 0; it < iterations; ++it) {
            std::vector<double> eff(m);
            for (size_t k = 0; k < m; ++k) eff[k] = psi[k] / scale2;
            if (!SolveTranslations(n, M, eff, span, &v)) return false;
            if (rescale && it == 0) estimate_scale();
            for (size_t k = 0; k < m; ++k) {
                double r2, mah;
                residual2(k, v, &r2, &mah);
                if (it < 2) {  // a heavy-tailed start (Cauchy) so a contaminated first fit cannot zero the good pairs
                    psi[k] = 1.0 / (1.0 + mah / (scale2 * kCauchy2));
                } else {  // then a redescending one (Tukey's biweight): a pair 4 sigma out counts nothing
                    const double u = mah / (scale2 * kTukey2);
                    psi[k] = u >= 1.0 ? 0.0 : (1.0 - u) * (1.0 - u);
                }
            }
        }
        std::vector<double> eff(m);
        for (size_t k = 0; k < m; ++k) eff[k] = psi[k] / scale2;
        return SolveTranslations(n, M, eff, span, &v);
    };
    bool ok = irls(6, true);

    if (ok && turns && m > 0) {
        // The turns and scales: log s_g - log s_f = log s_fg, each pair weighted by its turn information x its robust weight.
        std::vector<int> F, G;
        std::vector<double> w, rl, rt;
        double wmax = 0.0;
        for (size_t k = 0; k < m; ++k) {
            const StabPair& p = pairs[use[k]];
            const double re = 1.0 + p.ta, im = p.tb, mag2 = re * re + im * im;
            if (!(mag2 > 1e-6) || !std::isfinite(mag2) || !(p.wturn > 0.0) || !std::isfinite(p.wturn)) continue;
            F.push_back(p.f);
            G.push_back(p.g);
            w.push_back(p.wturn * psi[k]);
            rl.push_back(0.5 * std::log(mag2));
            rt.push_back(std::atan2(im, re));
            wmax = std::max(wmax, w.back());
        }
        std::vector<double> xl, xt;
        if (!F.empty() && SolveScalars(n, F, G, w, rl, wmax, span, &xl) && SolveScalars(n, F, G, w, rt, wmax, span, &xt)) {
            for (int i = 0; i < n; ++i) {
                sl[(size_t)i] = xl[(size_t)i];
                st[(size_t)i] = xt[(size_t)i];
            }
            // The translations again, every measurement carried to the common frame: v_g - v_f = e_fg / s_g.
            for (size_t k = 0; k < m; ++k) {
                const StabPair& p = pairs[use[k]];
                const double mg = std::exp(sl[(size_t)p.g]), th = st[(size_t)p.g];
                const double c = std::cos(th), s = std::sin(th);  // e / s_g = e e^{-i th} / |s_g|
                M[k].rx = (p.dx * c + p.dy * s) / mg;
                M[k].ry = (-p.dx * s + p.dy * c) / mg;
                // the information turned with it: |s_g|^2 R(-th) J R(-th)^T
                const double a = p.jxx, b = p.jxy, d = p.jyy;
                M[k].wxx = mg * mg * (c * c * a + 2.0 * c * s * b + s * s * d);
                M[k].wyy = mg * mg * (s * s * a - 2.0 * c * s * b + c * c * d);
                M[k].wxy = mg * mg * ((c * c - s * s) * b + c * s * (d - a));
            }
            ok = irls(3, false);
        }
    }

    if (!ok) return;  // the poses stay the identity (not positive definite: only on non-finite input, filtered above)
    std::vector<double> prec((size_t)n, 0.0);
    double sse = 0.0;
    int down = 0;
    for (size_t k = 0; k < m; ++k) {
        double r2, mah;
        residual2(k, v, &r2, &mah);
        sse += r2;
        if (psi[k] < 0.3) ++down;
        const double info = psi[k] / scale2 * 0.5 * (M[k].wxx + M[k].wyy);
        prec[(size_t)M[k].f] += info;
        prec[(size_t)M[k].g] += info;
    }
    for (int i = 0; i < n; ++i) {
        StabPose& q = (*out)[(size_t)i];
        const double mag = std::exp(sl[(size_t)i]), sr = mag * std::cos(st[(size_t)i]), si = mag * std::sin(st[(size_t)i]);
        const double vx = v[2 * (size_t)i], vy = v[2 * (size_t)i + 1];
        q.ex = sr * vx - si * vy;  // e = s v
        q.ey = sr * vy + si * vx;
        q.a = sr - 1.0;
        q.b = si;
        q.precision = prec[(size_t)i];
    }
    if (stats) {
        stats->pairs = (int)m;
        stats->downweighted = down;
        stats->rms_px = m > 0 ? std::sqrt(sse / (double)m) : 0.0;
    }
}

}  // namespace mrd
