// mrd_core: stabilization v1 / v2 (see mrd/stabilize.h). Device mirror:
// core/kernels/mrd_stab_device.h — same statements, same order.
#include "mrd/stabilize.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <vector>

#include "mrd/warp.h"

namespace mrd {
namespace {

template <class P>
inline int StabTapQ(const ConstView<P>& v, int ix, int iy) {
    if (v.w <= 0 || ix < 0 || iy < 0 || ix >= v.w || iy >= v.h) return 0;
    return StabQ(Traits<P>::load(v.at(ix, iy)));
}

// q averaged over the 3x3 neighborhood (rounded): the sub-pixel step's
// signal — smooth enough to linearize where single pixels alias.
template <class P>
inline int StabTapQ3(const ConstView<P>& v, int ix, int iy) {
    int s = 0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) s += StabTapQ(v, ix + i, iy + j);
    return (s + 4) / 9;
}

inline float StabSmooth(float e0, float e1, float x) {
    float k = (x - e0) / (e1 - e0);
    k = k < 0.f ? 0.f : (k > 1.f ? 1.f : k);
    return k * k * (3.f - 2.f * k);
}

}  // namespace

template <class P>
int StabSad(const ConstView<P>& cur, const ConstView<P>& f, const StabArgs& a, int r, int cx0, int cy0, int fx0,
            int fy0, int dx, int dy, int i0, int i1, int j0, int j1) {
    int s = 0;
    for (int j = j0; j < j1; ++j) {
        const int py = StabGridPos(j, a.gy, a.lh, r);
        for (int i = i0; i < i1; ++i) {
            const int px = StabGridPos(i, a.gx, a.lw, r);
            const int qc = StabTapQ(cur, px - cx0, py - cy0);
            const int qf = StabTapQ(f, px + dx - fx0, py + dy - fy0);
            s += qc > qf ? qc - qf : qf - qc;
        }
    }
    return s;
}

void StabPick(const float* sad, int r, int* ix, int* iy) {
    const int n = 2 * r + 1;
    int bi = r, bj = r;
    float best = sad[r * n + r] + 1.f;  // any entry beats it; the scan decides
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const float s = sad[j * n + i];
            if (s < best) {
                best = s;
                bi = i;
                bj = j;
            }
        }
    *ix = bi;
    *iy = bj;
}

namespace {

// The integer sums of one Lucas-Kanade step (see mrd/stabilize.h): A = sum gx^2, B = sum gx gy, C = sum gy^2,
// U = sum gx e, V = sum gy e, and E = sum e^2 (the residual before the step; the analysis' noise estimate).
struct LkSums {
    int sa = 0, sb = 0, sc = 0, su = 0, sv = 0, se = 0;
    int n = 0, sqc = 0, sqc2 = 0, sqf = 0, sqf2 = 0;  // the grid points and the sums of the two frames' q3 and q3^2
};

template <class P>
LkSums StabLkSums(const ConstView<P>& cur, const ConstView<P>& f, const StabArgs& a, int r, int cx0, int cy0, int fx0,
                  int fy0, int dx, int dy, int i0, int i1, int j0, int j1) {
    LkSums s;
    for (int j = j0; j < j1; ++j) {
        const int py = StabGridPos(j, a.gy, a.lh, r);
        for (int i = i0; i < i1; ++i) {
            const int px = StabGridPos(i, a.gx, a.lw, r);
            const int qc = StabTapQ3(cur, px - cx0, py - cy0);
            const int tx = px + dx - fx0, ty = py + dy - fy0;
            const int qf = StabTapQ3(f, tx, ty);
            const int e = qf - qc;
            const int gx = StabTapQ3(f, tx + 1, ty) - StabTapQ3(f, tx - 1, ty);
            const int gy = StabTapQ3(f, tx, ty + 1) - StabTapQ3(f, tx, ty - 1);
            s.n += 1;
            s.sqc += qc;
            s.sqc2 += qc * qc;
            s.sqf += qf;
            s.sqf2 += qf * qf;
            s.sa += gx * gx;
            s.sb += gx * gy;
            s.sc += gy * gy;
            s.su += gx * e;
            s.sv += gy * e;
            s.se += e * e;
        }
    }
    return s;
}

// The step and the texture from the sums (the arithmetic StabRefine always had).
void LkSolve(const LkSums& s, int subpixel, float* ox, float* oy, float* tex) {
    const float fa = (float)s.sa, fb = (float)s.sb, fc = (float)s.sc, fu = (float)s.su, fv = (float)s.sv;
    const float det = fa * fc - fb * fb;
    const float tr = fa + fc;
    float x = 0.f, y = 0.f;
    if (subpixel != 0 && tr > 0.f && det > 0.01f * tr * tr) {
        x = 2.f * (fb * fv - fc * fu) / det;
        y = 2.f * (fb * fu - fa * fv) / det;
        x = x < -1.f ? -1.f : (x > 1.f ? 1.f : x);
        y = y < -1.f ? -1.f : (y > 1.f ? 1.f : y);
    }
    *ox = x;
    *oy = y;
    const float dd = (fa - fc) * (fa - fc) + 4.f * fb * fb;
    const float lmin = 0.5f * (tr - std::sqrt(dd));
    *tex = lmin > 0.f ? lmin : 0.f;
}

}  // namespace

template <class P>
void StabRefine(const ConstView<P>& cur, const ConstView<P>& f, const StabArgs& a, int r, int cx0, int cy0, int fx0,
                int fy0, int dx, int dy, int i0, int i1, int j0, int j1, int subpixel, float* ox, float* oy,
                float* tex) {
    LkSolve(StabLkSums(cur, f, a, r, cx0, cy0, fx0, fy0, dx, dy, i0, i1, j0, j1), subpixel, ox, oy, tex);
}

void StabFitTurn(const float* dx, const float* dy, const float* tex, const float* X, const float* Y, float L,
                 float tx, float ty, float* ta, float* tb) {
    float tmax = 0.f;
    for (int q = 0; q < 4; ++q) tmax = tex[q] > tmax ? tex[q] : tmax;
    float w[4];
    for (int q = 0; q < 4; ++q) w[q] = tmax > 0.f ? tex[q] / tmax : 0.f;
    // The third-best relative texture (the second smallest of the four).
    float lo1 = 1e30f, lo2 = 1e30f;
    for (int q = 0; q < 4; ++q) {
        if (w[q] < lo1) {
            lo2 = lo1;
            lo1 = w[q];
        } else if (w[q] < lo2) {
            lo2 = w[q];
        }
    }
    float sxx = 0.f, sa = 0.f, sb = 0.f, sw = 0.f;
    for (int q = 0; q < 4; ++q) {
        const float ex = dx[q] - tx, ey = dy[q] - ty;
        sxx += w[q] * (X[q] * X[q] + Y[q] * Y[q]);
        sa += w[q] * (X[q] * ex + Y[q] * ey);
        sb += w[q] * (X[q] * ey - Y[q] * ex);
        sw += w[q];
    }
    float fa = sxx > 1e-6f ? sa / sxx : 0.f;
    float fb = sxx > 1e-6f ? sb / sxx : 0.f;
    fa = fa < -0.25f ? -0.25f : (fa > 0.25f ? 0.25f : fa);
    fb = fb < -0.25f ? -0.25f : (fb > 0.25f ? 0.25f : fb);
    float spread = 0.f, rr = 0.f, lever = 1e30f;
    for (int q = 0; q < 4; ++q) {
        const float mx = fa * X[q] - fb * Y[q], my = fb * X[q] + fa * Y[q];
        const float m2 = mx * mx + my * my;
        spread = m2 > spread ? m2 : spread;
        const float px = mx - (dx[q] - tx), py = my - (dy[q] - ty);
        rr += w[q] * (px * px + py * py);
        const float lq = std::sqrt(X[q] * X[q] + Y[q] * Y[q]) / L;
        lever = lq < lever ? lq : lever;
    }
    const float rms = std::sqrt(sw > 1e-6f ? rr / sw : 0.f);
    const float g = StabSmooth(0.05f, 0.2f, lo2) * StabSmooth(0.15f, 0.35f, std::sqrt(spread)) *
                    StabSmooth(0.15f, 0.3f, lever) * (1.f - StabSmooth(0.5f, 1.5f, rms));
    *ta = fa * g;
    *tb = fb * g;
}

void StabPathTurn(const float* ta, const float* tb, const StabArgs& a, float* A, float* B) {
    float sa = 0.f, sb = 0.f, sw = a.cur_w;
    for (int k = 0; k < a.n; ++k) {
        if (a.w[k] == 0.f) continue;
        sa += a.w[k] * ta[k];
        sb += a.w[k] * tb[k];
        sw += a.w[k];
    }
    *A = (sw > 1e-6f ? sa / sw : 0.f) * a.amount;
    *B = (sw > 1e-6f ? sb / sw : 0.f) * a.amount;
}

void StabPath(const float* dx, const float* dy, const StabArgs& a, float* mx, float* my) {
    float sx = 0.f, sy = 0.f, sw = a.cur_w;
    for (int k = 0; k < a.n; ++k) {
        if (a.w[k] == 0.f) continue;
        sx += a.w[k] * dx[k];
        sy += a.w[k] * dy[k];
        sw += a.w[k];
    }
    float x = sw > 1e-6f ? sx / sw : 0.f;
    float y = sw > 1e-6f ? sy / sw : 0.f;
    x = x * a.amount;
    y = y * a.amount;
    const float len = std::sqrt(x * x + y * y);
    if (len > a.max_corr && len > 0.f) {
        const float s = a.max_corr / len;
        x = x * s;
        y = y * s;
    }
    *mx = x;
    *my = y;
}

namespace {

template <class P>
constexpr bool IsPlane() {
    return std::is_same<P, PxQ>::value;
}

}  // namespace

namespace {

// What the match says about its own reliability (mrd/stabilize.h, StabInfo). `sad` is the whole-grid S table, (bi, bj)
// its minimum, gs the Lucas-Kanade sums there, (fx, fy) the sub-pixel step taken (0 when Subpixel is off).
void StabFillInfo(const StabArgs& a, int r, const std::vector<float>& sad, int bi, int bj, const LkSums& gs, float fx,
                  float fy, StabInfo* info) {
    const int n = 2 * r + 1;
    const double best = (double)sad[(size_t)bj * n + bi];
    // Robust significance of the minimum: against the bulk of the table (median, MAD) and against its own neighbours.
    {
        std::vector<float> t(sad.begin(), sad.end());
        const size_t mid = t.size() / 2;
        std::nth_element(t.begin(), t.begin() + (std::ptrdiff_t)mid, t.end());
        const double med = (double)t[mid];
        for (float& x : t) x = (float)std::fabs((double)x - med);
        std::nth_element(t.begin(), t.begin() + (std::ptrdiff_t)mid, t.end());
        const double mad = 1.4826 * (double)t[mid];
        const double depth = med - best;
        info->z = (float)(depth > 0.0 ? depth / (mad + 1e-3 * (med + 1.0)) : 0.0);
        double nb = 0.0;
        int cnt = 0;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = bi + dx, y = bj + dy;
                if ((dx == 0 && dy == 0) || x < 0 || y < 0 || x >= n || y >= n) continue;
                nb += (double)sad[(size_t)y * n + x];
                ++cnt;
            }
        info->basin = (float)(depth > 0.0 && cnt > 0 ? (nb / cnt - best) / depth : 1.0);
        if (!(depth > 0.0)) {  // a table with no minimum below its bulk (flat frames, ties everywhere): nothing was found
            info->z = 0.f;
            info->basin = 1.f;
            info->jxx = info->jxy = info->jyy = 0.0;
            info->sigma_e = 0.f;
            const double N0 = (double)gs.n;
            if (N0 > 0.0) {
                const double mc = (double)gs.sqc / N0, mf = (double)gs.sqf / N0;
                const double vc = (double)gs.sqc2 / N0 - mc * mc, vf = (double)gs.sqf2 / N0 - mf * mf;
                info->std_cur = (float)std::sqrt(vc > 0.0 ? vc : 0.0);
                info->std_f = (float)std::sqrt(vf > 0.0 ? vf : 0.0);
            }
            return;
        }
    }
    {
        const double N = (double)gs.n;
        if (N > 0.0) {
            const double mc = (double)gs.sqc / N, mf = (double)gs.sqf / N;
            const double vc = (double)gs.sqc2 / N - mc * mc, vf = (double)gs.sqf2 / N - mf * mf;
            info->std_cur = (float)std::sqrt(vc > 0.0 ? vc : 0.0);
            info->std_f = (float)std::sqrt(vf > 0.0 ? vf : 0.0);
        }
    }
    // Information of the translation: the Lucas-Kanade model f(p + d + t) ~ f(p + d) + (g / 2) . t with g the central
    // difference (twice the gradient) gives the normal matrix G / 4 and, over the grid points N (each one residual
    // e), the information (G / 4) / sigma_e^2. sigma_e^2 is measured after the step taken: SSE(t) = E + t . (U, V) +
    // t^T G t / 4, floored at 0.25 (an 8-bit luma level's quantization), over N - 2 degrees of freedom.
    const double A = (double)gs.sa, B = (double)gs.sb, C = (double)gs.sc, U = (double)gs.su, V = (double)gs.sv;
    const double N = (double)a.gx * (double)a.gy;
    const double t0 = (double)fx, t1 = (double)fy;
    double sse = (double)gs.se + t0 * U + t1 * V + 0.25 * (A * t0 * t0 + 2.0 * B * t0 * t1 + C * t1 * t1);
    if (sse < 0.0) sse = 0.0;
    double var_e = sse / (N > 2.0 ? N - 2.0 : 1.0);
    if (var_e < 0.25) var_e = 0.25;
    info->sigma_e = (float)std::sqrt(var_e);
    info->jxx = A / (4.0 * var_e);
    info->jxy = B / (4.0 * var_e);
    info->jyy = C / (4.0 * var_e);
}

}  // namespace

template <class P>
StabMotion StabMeasure(const ConstView<P>& cur, const ConstView<P>& f, const StabArgs& a, int cx0, int cy0, int fx0,
                       int fy0, StabInfo* info) {
    const int r = StabRadius(a);
    const int n = 2 * r + 1;
    const bool turn = a.motion == 2;
    std::vector<float> sad((size_t)n * n);
    std::vector<int> sq(turn ? (size_t)4 * n * n : 0);
    bool fast = false;
    if constexpr (IsPlane<P>()) {
        fast = cx0 == 0 && cy0 == 0 && fx0 == 0 && fy0 == 0 && cur.w == a.lw && cur.h == a.lh && f.w == a.lw &&
               f.h == a.lh && r > 0 && a.gx > 0 && a.gy > 0;
    }
    if (fast) {
        if constexpr (IsPlane<P>()) {
            std::vector<int> tabs;
            StabSadTablesQ(cur, f, a, r, turn, &tabs);
            if (!turn) {
                for (size_t e = 0; e < (size_t)n * n; ++e) sad[e] = (float)tabs[e];
            } else {
                for (size_t e = 0; e < (size_t)4 * n * n; ++e) sq[e] = tabs[e];
                for (size_t e = 0; e < (size_t)n * n; ++e)
                    sad[e] = (float)(sq[e] + sq[(size_t)n * n + e] + sq[2 * (size_t)n * n + e] + sq[3 * (size_t)n * n + e]);
            }
        }
    } else if (!turn) {
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                sad[(size_t)j * n + i] =
                    (float)StabSad(cur, f, a, r, cx0, cy0, fx0, fy0, i - r, j - r, 0, a.gx, 0, a.gy);
    } else {  // the quarter tables; the whole-grid table is their (exact, integer) sum
        for (int q = 0; q < 4; ++q) {
            int i0, i1, j0, j1;
            StabQuarter(a, q, &i0, &i1, &j0, &j1);
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    sq[((size_t)q * n + j) * n + i] =
                        StabSad(cur, f, a, r, cx0, cy0, fx0, fy0, i - r, j - r, i0, i1, j0, j1);
        }
        for (size_t e = 0; e < (size_t)n * n; ++e)
            sad[e] = (float)(sq[e] + sq[(size_t)n * n + e] + sq[2 * (size_t)n * n + e] + sq[3 * (size_t)n * n + e]);
    }
    int bi = r, bj = r;
    StabPick(sad.data(), r, &bi, &bj);
    float fx = 0.f, fy = 0.f, gtex = 0.f;
    LkSums gs;
    if (a.subpixel != 0 || info) gs = StabLkSums(cur, f, a, r, cx0, cy0, fx0, fy0, bi - r, bj - r, 0, a.gx, 0, a.gy);
    if (a.subpixel != 0) LkSolve(gs, 1, &fx, &fy, &gtex);
    StabMotion m;
    m.dx = (float)(bi - r) + fx;
    m.dy = (float)(bj - r) + fy;
    if (info) StabFillInfo(a, r, sad, bi, bj, gs, fx, fy, info);
    if (!turn) return m;
    const float hx = (float)a.lw * 0.5f, hy = (float)a.lh * 0.5f;
    float QX[4], QY[4];
    for (int q = 0; q < 4; ++q) StabQuarterCenter(a, r, q, &QX[q], &QY[q]);
    float qdx[4], qdy[4], qtex[4];
    std::vector<float> one((size_t)n * n);
    for (int q = 0; q < 4; ++q) {
        int i0, i1, j0, j1;
        StabQuarter(a, q, &i0, &i1, &j0, &j1);
        for (size_t e = 0; e < (size_t)n * n; ++e) one[e] = (float)sq[(size_t)q * n * n + e];
        int qi = r, qj = r;
        StabPick(one.data(), r, &qi, &qj);
        float qfx = 0.f, qfy = 0.f;
        StabRefine(cur, f, a, r, cx0, cy0, fx0, fy0, qi - r, qj - r, i0, i1, j0, j1, a.subpixel, &qfx, &qfy, &qtex[q]);
        qdx[q] = (float)(qi - r) + qfx;
        qdy[q] = (float)(qj - r) + qfy;
    }
    StabFitTurn(qdx, qdy, qtex, QX, QY, std::sqrt(hx * hx + hy * hy), m.dx, m.dy, &m.ta, &m.tb);
    return m;
}

void StabPathFromMotions(const StabMotion* m, const StabArgs& a, float* mx, float* my, float* A, float* B) {
    float dx[kTimeMaxFrames] = {}, dy[kTimeMaxFrames] = {};
    float ta[kTimeMaxFrames] = {}, tb[kTimeMaxFrames] = {};
    StabArgs c = a;  // StabPath / StabPathTurn read c.n entries of the arrays above: never more than they hold
    c.n = a.n < 0 ? 0 : (a.n < kTimeMaxFrames ? a.n : kTimeMaxFrames);
    for (int k = 0; k < c.n; ++k) {
        if (c.w[k] == 0.f) continue;
        dx[k] = m[k].dx;
        dy[k] = m[k].dy;
        ta[k] = m[k].ta;
        tb[k] = m[k].tb;
    }
    StabPath(dx, dy, c, mx, my);
    *A = 0.f;
    *B = 0.f;
    if (a.motion == 2) StabPathTurn(ta, tb, c, A, B);
}

template <class P>
void StabApply(const ConstView<P>& cur, const View<P>& dst, const StabArgs& a, float mx, float my, float A, float B) {
    const int cx0 = (int)a.layer_x0 - a.origin_x, cy0 = (int)a.layer_y0 - a.origin_y;
    const float hx = (float)a.lw * 0.5f, hy = (float)a.lh * 0.5f;
    const float iz = a.zoom > 1e-3f ? 1.f / a.zoom : 1000.f;
    const float ia = 1.f + A, idet = 1.f / (ia * ia + B * B);
    for (int y = 0; y < dst.h; ++y)
        for (int x = 0; x < dst.w; ++x) {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            float sx, sy;
            if (A == 0.f && B == 0.f) {
                sx = hx + (lx - hx) * iz - mx;
                sy = hy + (ly - hy) * iz - my;
            } else {  // the similarity's exact inverse
                const float ex = (lx - hx) * iz - mx, ey = (ly - hy) * iz - my;
                sx = hx + (ia * ex + B * ey) * idet;
                sy = hy + (ia * ey - B * ex) * idet;
            }
            dst.at(x, y) = Traits<P>::store(WarpSample(cur, sx - (float)cx0, sy - (float)cy0, (WarpEdge)a.edge));
        }
}

template <class P>
void StabSigCompute(const ConstView<P>& v, int lw, int lh, int cx0, int cy0, uint8_t out[kStabSigBytes]) {
    for (int i = 0; i < kStabSigBytes; ++i) out[i] = 0;
    for (int cj = 0; cj < 4; ++cj)
        for (int ci = 0; ci < 4; ++ci) {
            int sum = 0;
            for (int sj = 0; sj < 16; ++sj) {
                const int py = ((2 * (cj * 16 + sj) + 1) * lh) / 128;
                for (int si = 0; si < 16; ++si) {
                    const int px = ((2 * (ci * 16 + si) + 1) * lw) / 128;
                    sum += StabTapQ(v, px - cx0, py - cy0);
                }
            }
            const int code = (sum >> 12) > 15 ? 15 : (sum >> 12);
            const int cell = cj * 4 + ci;
            out[cell >> 1] = (uint8_t)(out[cell >> 1] | (code << ((cell & 1) * 4)));
        }
}

// Two rules, the second only consulted when the first fails (so everything the absolute rule accepted is still
// accepted): (1) the codes agree cell by cell (every |d| <= 3, sum of (|d| - 1)+ <= 3); (2) they agree after the
// least-squares gain and offset b ~ g a + o over the 16 cells, with 0.5 <= g <= 2, judged by the same thresholds on
// the residuals. Rule 2 keeps an analysis valid when only the exposure / grade above the effect changed (the motion
// it describes did not); a different layout of light and dark still fails it. Exact integer arithmetic (no overflow:
// codes <= 15, sums <= 4.5e8), mirrored statement for statement by MrdStabSigOk on the device. A near-flat
// thumbnail (variance < 1 code^2) has no layout to fit: only rule 1 can accept it.
bool StabSigMatch(const uint8_t a[kStabSigBytes], const uint8_t b[kStabSigBytes]) {
    int ca[16], cb[16];
    int excess = 0, worst = 0;
    for (int cell = 0; cell < 16; ++cell) {
        ca[cell] = (a[cell >> 1] >> ((cell & 1) * 4)) & 15;
        cb[cell] = (b[cell >> 1] >> ((cell & 1) * 4)) & 15;
        const int d = ca[cell] > cb[cell] ? ca[cell] - cb[cell] : cb[cell] - ca[cell];
        if (d > worst) worst = d;
        if (d > 1) excess += d - 1;
    }
    if (excess <= 3 && worst <= 3) return true;
    int sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
    for (int i = 0; i < 16; ++i) {
        sa += ca[i];
        sb += cb[i];
        saa += ca[i] * ca[i];
        sbb += cb[i] * cb[i];
        sab += ca[i] * cb[i];
    }
    const int va = 16 * saa - sa * sa, vb = 16 * sbb - sb * sb, cov = 16 * sab - sa * sb;
    if (va < 256 || vb < 256) return false;
    if (2 * cov < va || cov > 2 * va) return false;
    const int unit = 16 * va;  // a residual of one code, in the units of `r` below
    int ex = 0;
    for (int i = 0; i < 16; ++i) {
        const int r = va * (16 * cb[i] - sb) - cov * (16 * ca[i] - sa);
        const int d = r < 0 ? -r : r;
        if (d > 3 * unit) return false;
        if (d > unit) ex += d - unit;
    }
    return ex <= 3 * unit;
}

template <class P>
StabSource StabRender(const ConstView<P>& cur, const ConstView<P>* frames, const View<P>& dst, const StabArgs& a) {
    const int cx0 = (int)a.layer_x0 - a.origin_x, cy0 = (int)a.layer_y0 - a.origin_y;
    StabArgs c = a;
    c.n = a.n < 0 ? 0 : (a.n < kTimeMaxFrames ? a.n : kTimeMaxFrames);
    StabSource src = kStabLive;
    if (c.preset != 0) {
        src = kStabPreset;
        if (c.sig_check != 0) {  // the analysis describes this frame only while the picture still is the one it saw
            uint8_t now[kStabSigBytes];
            StabSigCompute(cur, c.lw, c.lh, cx0, cy0, now);
            if (!StabSigMatch(now, c.sig)) src = kStabPresetRejected;
        }
    }
    float mx = 0.f, my = 0.f, A = 0.f, B = 0.f;
    if (src == kStabPreset) {
        mx = c.pre_mx;
        my = c.pre_my;
        A = c.pre_a;
        B = c.pre_b;
    } else {
        StabMotion mo[kTimeMaxFrames];
        for (int k = 0; k < c.n; ++k) {
            if (c.w[k] == 0.f) continue;
            const int fx0 = (int)c.layer_x0 - c.f_origin_x[k], fy0 = (int)c.layer_y0 - c.f_origin_y[k];
            mo[k] = StabMeasure(cur, frames[k], c, cx0, cy0, fx0, fy0);
        }
        StabPathFromMotions(mo, c, &mx, &my, &A, &B);
    }
    StabApply(cur, dst, c, mx, my, A, B);
    return src;
}

template void StabRefine<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const StabArgs&, int, int, int, int,
                              int, int, int, int, int, int, int, int, float*, float*, float*);
template int StabSad<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const StabArgs&, int, int, int, int, int,
                          int, int, int, int, int, int);
template StabMotion StabMeasure<Px8>(const ConstView<Px8>&, const ConstView<Px8>&, const StabArgs&, int, int, int, int, StabInfo*);
template StabMotion StabMeasure<Px16>(const ConstView<Px16>&, const ConstView<Px16>&, const StabArgs&, int, int, int, int, StabInfo*);
template StabMotion StabMeasure<PxF>(const ConstView<PxF>&, const ConstView<PxF>&, const StabArgs&, int, int, int, int, StabInfo*);
template StabMotion StabMeasure<PxQ>(const ConstView<PxQ>&, const ConstView<PxQ>&, const StabArgs&, int, int, int, int, StabInfo*);
template void StabApply<Px8>(const ConstView<Px8>&, const View<Px8>&, const StabArgs&, float, float, float, float);
template void StabApply<Px16>(const ConstView<Px16>&, const View<Px16>&, const StabArgs&, float, float, float, float);
template void StabApply<PxF>(const ConstView<PxF>&, const View<PxF>&, const StabArgs&, float, float, float, float);
template StabSource StabRender<Px8>(const ConstView<Px8>&, const ConstView<Px8>*, const View<Px8>&, const StabArgs&);
template StabSource StabRender<Px16>(const ConstView<Px16>&, const ConstView<Px16>*, const View<Px16>&, const StabArgs&);
template StabSource StabRender<PxF>(const ConstView<PxF>&, const ConstView<PxF>*, const View<PxF>&, const StabArgs&);
template void StabSigCompute<Px8>(const ConstView<Px8>&, int, int, int, int, uint8_t*);
template void StabSigCompute<Px16>(const ConstView<Px16>&, int, int, int, int, uint8_t*);
template void StabSigCompute<PxF>(const ConstView<PxF>&, int, int, int, int, uint8_t*);

template void StabSigCompute<PxQ>(const ConstView<PxQ>&, int, int, int, int, uint8_t*);

}  // namespace mrd
