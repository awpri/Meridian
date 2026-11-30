// mrd_core: the depth estimation engine (see mrd/depth.h). Device mirror:
// core/kernels/mrd_depth_device.h — same statements, same order.
#include "mrd/depth.h"

#include <algorithm>

namespace mrd {
namespace {

// Tuning constants (mirrored in the device header).
constexpr float kGainHaze = 1.0f, kGainDetail = 0.8f, kGainSat = 0.3f, kGainSharp = 0.5f, kGainPar = 9.0f;
constexpr float kDevClamp = 0.5f;       // max near-ness deviation a cue may propose from the prior
constexpr float kSlopeMin = 0.2f;       // gain cap: 1 / slope <= 5
constexpr float kSharpScale = 0.8f;      // sharpness: near-ness per unit of sharpness above the row's typical value
constexpr float kW0 = 1.0f;             // weight of the prior estimate
constexpr float kDead = 0.10f;          // dead band: a cue's deviation from the prior counts only beyond this
constexpr float kConfMin = 0.5f;        // confidence a cell needs to enter a row median
constexpr int kRowSmooth = 3;           // baseline smoothing: +- rows
constexpr float kHorizonMax = 0.7f;
constexpr int kParMeanR = 2;            // parallax: the block vectors are averaged over (2 R + 1)^2 blocks before the field is read
constexpr float kSkyRamp = 3.f;         // parallax fades out over this many cells above the sky boundary


inline float PxLuma(const F4& c) {
    const float a = DepthClamp01(c.a);
    return DepthLuma(DepthClamp01(c.r) * a, DepthClamp01(c.g) * a, DepthClamp01(c.b) * a);
}

// A deviation from the prior counts beyond a dead band (which absorbs the cues' noise on surfaces the prior
// already explains) and in full from twice the band on: d x smoothstep(dead, 2 dead, |d|).
inline float Dead(float d) {
    const float m = d < 0.f ? -d : d;
    return d * DepthSmooth(kDead, 2.f * kDead, m);
}

}  // namespace

// ---------------------------------------------------------------- stage 1

template <class P>
void DepthDownCell(const ConstView<P>& f, int wx, int wy, const DepthGrid& g, int i, int j, PxF* A, DepthStat* B) {
    const int cell = g.cell;
    constexpr int kT = kDepthMaxCell + 2;
    const int x0 = i * cell, y0 = j * cell;
    const int nx = std::min(cell, g.lwI - x0), ny = std::min(cell, g.lhI - y0);
    // The tile holds the cell plus two more pixels to the right and below (inside the layer), for the lag pairs.
    const int tx = std::min(cell + 2, g.lwI - x0), ty = std::min(cell + 2, g.lhI - y0);
    float tile[kT * kT];
    float sa = 0.f, sr = 0.f, sg = 0.f, sb = 0.f, sy = 0.f, syy = 0.f;
    for (int y = 0; y < ty; ++y)
        for (int x = 0; x < tx; ++x) {
            const int fx = x0 + x - wx, fy = y0 + y - wy;
            float Y = 0.f;
            if (f.w > 0 && fx >= 0 && fy >= 0 && fx < f.w && fy < f.h) {
                const F4 c = Traits<P>::load(f.at(fx, fy));
                const float al = DepthClamp01(c.a);
                const float r = DepthClamp01(c.r) * al, gg = DepthClamp01(c.g) * al, b = DepthClamp01(c.b) * al;
                Y = DepthLuma(r, gg, b);
                if (x < nx && y < ny) {
                    sa += al;
                    sr += r;
                    sg += gg;
                    sb += b;
                    sy += Y;
                    syy += Y * Y;
                }
            }
            tile[y * kT + x] = Y;
        }
    const float N = (float)(nx * ny);
    const float inv = sa > 0.f ? 1.f / sa : 0.f;
    A->alpha = sa / N;
    A->red = sr * inv;
    A->green = sg * inv;
    A->blue = sb * inv;
    const float mean = sy / N;
    const float var = syy / N - mean * mean;
    B->var = var > 0.f ? var : 0.f;
    float d1 = 0.f, d2 = 0.f;
    int n1 = 0, n2 = 0;
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x) {
            const float v = tile[y * kT + x];
            if (x + 1 < tx) {
                const float d = tile[y * kT + x + 1] - v;
                d1 += d < 0.f ? -d : d;
                ++n1;
            }
            if (y + 1 < ty) {
                const float d = tile[(y + 1) * kT + x] - v;
                d1 += d < 0.f ? -d : d;
                ++n1;
            }
            if (x + 2 < tx) {
                const float d = tile[y * kT + x + 2] - v;
                d2 += d < 0.f ? -d : d;
                ++n2;
            }
            if (y + 2 < ty) {
                const float d = tile[(y + 2) * kT + x] - v;
                d2 += d < 0.f ? -d : d;
                ++n2;
            }
        }
    B->g1 = n1 > 0 ? d1 / (float)n1 : 0.f;
    B->g2 = n2 > 0 ? d2 / (float)n2 : 0.f;
    B->pad = 0.f;
}

// ---------------------------------------------------------------- stage 2

void DepthTemporalCell(const PxF* const* A, const DepthStat* const* B, const float* tw, int n, int cur, float tsigma,
                       int idx, PxF* oA, DepthStat* oB) {
    const PxF& c0 = A[cur][idx];
    float ws = 0.f, ar = 0.f, ag = 0.f, ab = 0.f, aa = 0.f, av = 0.f, a1 = 0.f, a2 = 0.f;
    for (int k = 0; k < n; ++k) {
        if (A[k] == nullptr || tw[k] <= 0.f) continue;
        const PxF& c = A[k][idx];
        const DepthStat& s = B[k][idx];
        float w = tw[k];
        if (k != cur) w = w * DepthTemporalGate(c, c0, tsigma);
        ws += w;
        ar += w * c.red;
        ag += w * c.green;
        ab += w * c.blue;
        aa += w * c.alpha;
        av += w * s.var;
        a1 += w * s.g1;
        a2 += w * s.g2;
    }
    const float inv = ws > 0.f ? 1.f / ws : 0.f;
    oA->red = ar * inv;
    oA->green = ag * inv;
    oA->blue = ab * inv;
    oA->alpha = aa * inv;
    oB->var = av * inv;
    oB->g1 = a1 * inv;
    oB->g2 = a2 * inv;
    oB->pad = 0.f;
}

// ---------------------------------------------------------------- stage 3

// Windows (cells): the dark channel's patch 7 x 7; detail 9 x 9; saturation and sharpness 5 x 5.
constexpr int kHazeR = 3, kDetailR = 4, kSharpR = 2;

void DepthCueCell(const PxF* SA, const DepthStat* SB, int wc, int hc, int i, int j, DepthCue* out) {
    float dc = 1.f, sg1 = 0.f, ss1 = 0.f, ss2 = 0.f, ssat = 0.f, swt = 0.f;
    int n9 = 0, n5 = 0;
    for (int dj = -kDetailR; dj <= kDetailR; ++dj)
        for (int di = -kDetailR; di <= kDetailR; ++di) {
            const int x = i + di, y = j + dj;
            if (x < 0 || y < 0 || x >= wc || y >= hc) continue;
            const PxF& c = SA[y * wc + x];
            const DepthStat& st = SB[y * wc + x];
            sg1 += st.g1;
            ++n9;
            const int ai = di < 0 ? -di : di, aj = dj < 0 ? -dj : dj;
            if (ai <= kHazeR && aj <= kHazeR) {
                float m = c.red < c.green ? c.red : c.green;
                m = m < c.blue ? m : c.blue;
                m = m * c.alpha;
                dc = m < dc ? m : dc;
            }
            if (ai <= kSharpR && aj <= kSharpR) {
                ss1 += st.g1;
                ss2 += st.g2;
                float mx = c.red > c.green ? c.red : c.green;
                mx = mx > c.blue ? mx : c.blue;
                float mn = c.red < c.green ? c.red : c.green;
                mn = mn < c.blue ? mn : c.blue;
                const float Y = DepthLuma(c.red, c.green, c.blue) * c.alpha;
                const float sat = mx > 1e-4f ? (mx - mn) / mx : 0.f;
                ssat += sat * Y;
                swt += Y;
                ++n5;
            }
        }
    const float d9 = sg1 / (float)n9;
    const float g1 = ss1 / (float)n5, g2 = ss2 / (float)n5;
    const PxF& c0 = SA[j * wc + i];
    const float Y0 = DepthLuma(c0.red, c0.green, c0.blue) * c0.alpha;
    out->f[0] = DepthClamp01(dc);
    out->f[1] = DepthClamp01(d9 * 8.f);
    out->f[2] = swt > 1e-4f ? DepthClamp01(ssat / swt) : 0.f;
    out->f[3] = g1 > 1e-4f ? DepthClamp01(2.f - g2 / g1) : 0.f;
    out->c[0] = 1.f;
    out->c[1] = DepthSmooth(0.006f, 0.025f, d9);
    out->c[2] = DepthSmooth(0.04f, 0.15f, Y0);
    out->c[3] = DepthSmooth(0.008f, 0.04f, g1);
}

// The first row (from the top) of column i that is not smooth, bright sky; hc when the whole column is.
// Smooth = the luma deviation of the 3 x 3 cell means under 0.015 (cell means have averaged the pixel noise).
float DepthSkyColumn(const PxF* SA, const DepthCue* cues, int wc, int hc, int i) {
    (void)cues;
    for (int j = 0; j < hc; ++j) {
        float sY = 0.f, sYY = 0.f;
        int n = 0;
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                const int x = i + di, y = j + dj;
                if (x < 0 || y < 0 || x >= wc || y >= hc) continue;
                const PxF& c = SA[y * wc + x];
                const float Y = DepthLuma(c.red, c.green, c.blue) * c.alpha;
                sY += Y;
                sYY += Y * Y;
                ++n;
            }
        const float mu = sY / (float)n;
        float v = sYY / (float)n - mu * mu;
        v = v > 0.f ? v : 0.f;
        if (!(v < 0.015f * 0.015f && mu > 0.3f)) return (float)j;
    }
    return (float)hc;
}

// The horizon (fraction of the height from the top): the median sky boundary over the columns (objects
// reaching into the sky are a minority), or 0 when under 4% of the height is sky.
float DepthHorizonOf(const float* col, int wc, int hc) {
    int h[1025] = {};
    const int nb = hc < 1024 ? hc : 1024;
    for (int i = 0; i < wc; ++i) {
        int b = (int)(col[i] * (float)nb / (float)hc);
        b = b > nb ? nb : b;
        ++h[b];
    }
    int cum = 0, med = 0;
    for (int b = 0; b <= nb; ++b) {
        cum += h[b];
        if (cum > wc / 2) {
            med = b;
            break;
        }
    }
    if ((float)med < 0.04f * (float)nb) return 0.f;
    const float y = ((float)med + 1.f) / (float)nb;  // the 3 x 3 window sees the edge one row early
    return y > kHorizonMax ? kHorizonMax : y;
}

// ---------------------------------------------------------------- stage 4

namespace {

inline int ParBin(float s) {
    int b = (int)std::floor((s + kDepthParRange) * 4.f);
    return b < 0 ? 0 : (b > kDepthParBins - 1 ? kDepthParBins - 1 : b);
}

// The q-th percentile of the n block projections from their cumulative 0.25 px histogram (cum[k] = blocks in
// bins < k, k = 0 .. kDepthParBins), each sample's mass spread uniformly over +-0.5 px about its bin (a 4-bin
// box: the cumulative count at edge k is (cum[k-1] + cum[k] + cum[k+1] + cum[k+2]) / 4) and read off by linear
// interpolation. The block vectors are integers: a percentile read from bin centres jumps by a whole pixel
// when a few blocks change bin, which moves the near-ness of every cell by up to 1 / range from one frame to
// the next (a 4 % flicker of the whole map under a moving camera); the spread percentile moves by the
// fraction of a pixel that the blocks that changed account for. All integer until the final division.
float ParPercentile(const int* cum, int n, float q) {
    auto C = [&](int i) { return i < 0 ? 0 : (i > kDepthParBins ? n : cum[i]); };
    const float t4 = 4.f * q * (float)n;
    int prev = C(-1) + C(0) + C(1) + C(2);
    if ((float)prev >= t4) return -kDepthParRange;
    for (int k = 0; k < kDepthParBins; ++k) {
        const int next = C(k) + C(k + 1) + C(k + 2) + C(k + 3);
        if ((float)next >= t4) return (float)k * 0.25f - kDepthParRange + 0.25f * (t4 - (float)prev) / (float)(next - prev);
        prev = next;
    }
    return kDepthParRange;
}

}  // namespace

float DepthLumaRow(const PxF* A, int wc, int j) {
    float s = 0.f;
    for (int i = 0; i < wc; ++i) {
        const PxF& c = A[j * wc + i];
        s += DepthLuma(c.red, c.green, c.blue) * c.alpha;
    }
    return s;
}

float DepthGainOf(const float* rows0, const float* rows1, int hc) {
    float s0 = 0.f, s1 = 0.f;
    for (int j = 0; j < hc; ++j) {
        s0 += rows0[j];
        s1 += rows1[j];
    }
    if (!(s0 > 1e-3f && s1 > 1e-3f)) return 1.f;
    const float g = s0 / s1;
    return g < 0.5f ? 0.5f : (g > 2.f ? 2.f : g);
}

void DepthParStatsOf(const int* vx, const int* vy, const int* ok, int nbx, int nb, DepthParStats* s) {
    *s = DepthParStats{};
    int n = 0;
    constexpr int kVBins = 105;  // vectors are bounded by 4 x kFlowMaxCoarse + 3 = 51
    int hx[kVBins] = {}, hy[kVBins] = {};
    for (int b = 0; b < nb; ++b) {
        if (!ok[b]) continue;
        const int ix = vx[b] + 52, iy = vy[b] + 52;
        ++hx[ix < 0 ? 0 : (ix > kVBins - 1 ? kVBins - 1 : ix)];
        ++hy[iy < 0 ? 0 : (iy > kVBins - 1 ? kVBins - 1 : iy)];
        ++n;
    }
    if (n < 6) return;
    int gx = 0, gy = 0;
    {
        int cum = 0;
        for (int k = 0; k < kVBins; ++k) {
            cum += hx[k];
            if (cum > n / 2) {
                gx = k - 52;
                break;
            }
        }
        cum = 0;
        for (int k = 0; k < kVBins; ++k) {
            cum += hy[k];
            if (cum > n / 2) {
                gy = k - 52;
                break;
            }
        }
    }
    long long sxx = 0, sxy = 0, syy = 0;
    int moving = 0;
    // Integer sums for the similarity fit below (block coordinates u, v; residual r = vector - global motion).
    long long su = 0, sv = 0, suu = 0, svv = 0, srx = 0, sry = 0, srxu = 0, srxv = 0, sryu = 0, sryv = 0;
    for (int b = 0; b < nb; ++b) {
        if (!ok[b]) continue;
        const long long rx = vx[b] - gx, ry = vy[b] - gy;
        sxx += rx * rx;
        sxy += rx * ry;
        syy += ry * ry;
        if (rx * rx + ry * ry >= 1) ++moving;
        const long long u = b % nbx, v = b / nbx;
        su += u;
        sv += v;
        suu += u * u;
        svv += v * v;
        srx += rx;
        sry += ry;
        srxu += rx * u;
        srxv += rx * v;
        sryu += ry * u;
        sryv += ry * v;
    }
    const long long tr = sxx + syy;
    s->gx = (float)gx;
    s->gy = (float)gy;
    if (tr * 4 < (long long)n) return;  // under 0.25 px^2 of residual motion per block: static
    // Parallax is a smooth field: a moving block is trusted when at least two of its eight neighbours moved
    // the same way (within 1 px per component). Noise, or a flicker the exposure match did not remove, makes
    // vectors that agree with nobody.
    int nmov = 0, ncoh = 0;
    for (int b = 0; b < nb; ++b) {
        if (!ok[b]) continue;
        const int rx = vx[b] - gx, ry = vy[b] - gy;
        if (rx * rx + ry * ry < 1) continue;
        ++nmov;
        const int bi = b % nbx, bj = b / nbx;
        int agree = 0;
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                const int x = bi + di, y = bj + dj;
                if ((di == 0 && dj == 0) || x < 0 || y < 0 || x >= nbx || y >= nb / nbx) continue;
                const int q = y * nbx + x;
                if (!ok[q]) continue;
                const int ex = vx[q] - vx[b], ey = vy[q] - vy[b];
                if ((ex < 0 ? -ex : ex) <= 1 && (ey < 0 ? -ey : ey) <= 1) ++agree;
            }
        if (agree >= 2) ++ncoh;
    }
    s->coh = nmov > 0 ? (float)ncoh / (float)nmov : 0.f;
    // A lens zoom or a camera roll moves the picture by a similarity about its centre (r = t + s p + theta J p):
    // it says nothing about depth, and on a 16:9 frame its residual covariance is anisotropic enough (the
    // x extent is 1.8 x the y extent) to pass the isotropy test below. The fraction of the residual energy
    // (about its mean) that the best similarity explains: ~1 for a zoom or a roll, ~0.25 for the lateral
    // parallax of a ground plane (a shear), less once objects stand out of it.
    {
        // Every numerator is an exact integer (scaled by n); only the final ratio is float.
        const long long N = n;
        const long long cuu = N * suu - su * su, cvv = N * svv - sv * sv;
        const long long pxu = N * srxu - srx * su, pxv = N * srxv - srx * sv;
        const long long pyu = N * sryu - sry * su, pyv = N * sryv - sry * sv;
        const long long etot = N * tr - (srx * srx + sry * sry);
        const long long qa = pxu + pyv, qb = pyu - pxv, dd = cuu + cvv;
        float sim = 0.f;
        if (dd > 0 && etot > 0) sim = ((float)qa * (float)qa + (float)qb * (float)qb) / ((float)dd * (float)etot);
        s->sim = sim < 0.f ? 0.f : (sim > 1.f ? 1.f : sim);
    }
    const float d = (float)(sxx - syy), e = 2.f * (float)sxy;
    const float root = std::sqrt(d * d + e * e);
    const float rho = 0.5f * ((float)tr + root) / (float)tr;
    const float th = 0.5f * std::atan2(e, d);
    float ux = std::cos(th), uy = std::sin(th);
    // Orientation: toward the bottom of the picture the ground is nearer, so the near axis is the one along
    // which the projection rises with the block row; with no such trend (|corr| < 0.15) the heavy tail of
    // the projection is "near" (inverse depth is right-skewed).
    float ss = 0.f, sy = 0.f, ssy = 0.f, sss = 0.f, syy2 = 0.f, m3 = 0.f;
    for (int b = 0; b < nb; ++b) {
        if (!ok[b]) continue;
        const float t = ((float)vx[b] - (float)gx) * ux + ((float)vy[b] - (float)gy) * uy;
        const float row = (float)(b / nbx);
        ss += t;
        sy += row;
        ssy += t * row;
        sss += t * t;
        syy2 += row * row;
        m3 += t * t * t;
    }
    const float fn = (float)n;
    const float cov = ssy - ss * sy / fn, vs = sss - ss * ss / fn, vy2 = syy2 - sy * sy / fn;
    const float corr = (vs > 1e-6f && vy2 > 1e-6f) ? cov / std::sqrt(vs * vy2) : 0.f;
    const bool flip = (corr > 0.15f || corr < -0.15f) ? corr < 0.f : m3 < 0.f;
    if (flip) {
        ux = -ux;
        uy = -uy;
    }
    std::vector<int> cum(kDepthParBins + 1, 0);
    for (int b = 0; b < nb; ++b) {
        if (!ok[b]) continue;
        const float t = ((float)vx[b] - (float)gx) * ux + ((float)vy[b] - (float)gy) * uy;
        ++cum[ParBin(t) + 1];
    }
    for (int k = 0; k < kDepthParBins; ++k) cum[k + 1] += cum[k];
    const float p10 = ParPercentile(cum.data(), n, 0.05f), p90 = ParPercentile(cum.data(), n, 0.95f);  // the 5th / 95th
    const float p25 = ParPercentile(cum.data(), n, 0.25f), p75 = ParPercentile(cum.data(), n, 0.75f);
    s->ux = ux;
    s->uy = uy;
    s->lo = p10;
    s->range = p90 - p10 > 0.25f ? p90 - p10 : 0.25f;
    // Camera parallax moves most of the textured picture (the median motion removed, over a third of the blocks
    // still move); a static camera with a person walking through moves a few blocks, and noise moves a few more.
    const float frac = (float)moving / (float)n;
    s->conf = DepthSmooth(1.5f, 3.5f, p75 - p25) * DepthSmooth(0.55f, 0.85f, rho) * DepthSmooth(6.f, 30.f, (float)n) *
              DepthSmooth(0.25f, 0.5f, frac) * DepthSmooth(0.45f, 0.75f, s->coh) *
              (1.f - DepthSmooth(0.4f, 0.7f, s->sim));
}

// The mean of the median-filtered block vectors over the (2 R + 1)^2 blocks about block (bi, bj) (clipped to the
// grid). The integer vectors move by whole pixels as the camera moves, so a field read from them shimmers by up to
// 1 / range of the near-ness from one frame to the next; the mean of integers is exact, and averaging a few blocks
// turns the staircase of a ramp into a ramp. The guided filter brings the object edges this blurs back.
void DepthParMeanBlock(const int* sx, const int* sy, int nbx, int nby, int bi, int bj, float* mx, float* my) {
    int ax = 0, ay = 0, n = 0;
    for (int dj = -kParMeanR; dj <= kParMeanR; ++dj)
        for (int di = -kParMeanR; di <= kParMeanR; ++di) {
            const int x = bi + di, y = bj + dj;
            if (x < 0 || y < 0 || x >= nbx || y >= nby) continue;
            ax += sx[y * nbx + x];
            ay += sy[y * nbx + x];
            ++n;
        }
    *mx = (float)ax / (float)n;
    *my = (float)ay / (float)n;
}

void DepthParCell(const float* mx, const float* my, const int* ok, int nbx, int nby, const DepthParStats& s, int i, int j,
                  float* near, float* conf) {
    const float B = (float)kDepthFlowBlock;
    const float u = ((float)i + 0.5f - 0.5f * B) / B, v = ((float)j + 0.5f - 0.5f * B) / B;
    const float fu = std::floor(u), fv = std::floor(v);
    const float tx = u - fu, ty = v - fv;
    int i0 = (int)fu, j0 = (int)fv;
    int i1 = i0 + 1, j1 = j0 + 1;
    i0 = i0 < 0 ? 0 : (i0 > nbx - 1 ? nbx - 1 : i0);
    i1 = i1 < 0 ? 0 : (i1 > nbx - 1 ? nbx - 1 : i1);
    j0 = j0 < 0 ? 0 : (j0 > nby - 1 ? nby - 1 : j0);
    j1 = j1 < 0 ? 0 : (j1 > nby - 1 ? nby - 1 : j1);
    const float vx = (1.f - ty) * ((1.f - tx) * mx[j0 * nbx + i0] + tx * mx[j0 * nbx + i1]) +
                     ty * ((1.f - tx) * mx[j1 * nbx + i0] + tx * mx[j1 * nbx + i1]);
    const float vy = (1.f - ty) * ((1.f - tx) * my[j0 * nbx + i0] + tx * my[j0 * nbx + i1]) +
                     ty * ((1.f - tx) * my[j1 * nbx + i0] + tx * my[j1 * nbx + i1]);
    const float t = (vx - s.gx) * s.ux + (vy - s.gy) * s.uy;
    *near = DepthClamp01((t - s.lo) / s.range);
    int bi = i / kDepthFlowBlock, bj = j / kDepthFlowBlock;
    bi = bi > nbx - 1 ? nbx - 1 : bi;
    bj = bj > nby - 1 ? nby - 1 : bj;
    *conf = s.conf * (ok[bj * nbx + bi] ? 1.f : 0.1f);
}

// ---------------------------------------------------------------- stage 5

void DepthRowOf(const DepthCue* cues, int wc, int j, DepthRow* out) {
    for (int k = 0; k < kDepthRowCues; ++k) {
        int h[kDepthBins] = {};
        int n = 0;
        for (int i = 0; i < wc; ++i) {
            if (cues[j * wc + i].c[k] < kConfMin) continue;
            int b = (int)(DepthClamp01(cues[j * wc + i].f[k]) * (float)kDepthBins);
            b = b > kDepthBins - 1 ? kDepthBins - 1 : b;
            ++h[b];
            ++n;
        }
        out->n[k] = (float)n;
        float q[3] = {0.f, 0.f, 0.f};  // 25th, 50th, 75th percentile (interpolated within the bin)
        if (n > 0) {
            for (int t = 0; t < 3; ++t) {
                const float target = (0.25f + 0.25f * (float)t) * (float)n;
                float cum = 0.f;
                for (int b = 0; b < kDepthBins; ++b) {
                    if (h[b] > 0 && cum + (float)h[b] >= target) {
                        q[t] = ((float)b + (target - cum) / (float)h[b]) / (float)kDepthBins;
                        break;
                    }
                    cum += (float)h[b];
                }
            }
        }
        out->b[k] = q[1];
        out->sp[k] = q[2] - q[0];
    }
}

// Which way each atmospheric cue points: haze (dark channel) is FAR when high, the rest NEAR.
inline float CueSign(int k) { return k == 0 ? -1.f : 1.f; }

// The cues' vertical trends against the ground prior: slope (cue units per unit near-ness) and trust 0..1.
void DepthCalibOf(const DepthRow* rows, int hc, float horizon, DepthCalib* out) {
    const float span = 1.f - horizon > 0.05f ? 1.f - horizon : 0.05f;
    for (int k = 0; k < kDepthRowCues; ++k) {
        float sw = 0.f, sp = 0.f, sb = 0.f, ssp = 0.f;
        for (int j = 0; j < hc; ++j) {
            const float w = rows[j].n[k] >= 8.f ? rows[j].n[k] : 0.f;
            if (w == 0.f) continue;
            const float p = DepthClamp01((((float)j + 0.5f) / (float)hc - horizon) / span);
            sw += w;
            sp += w * p;
            sb += w * rows[j].b[k];
            ssp += w * rows[j].sp[k];
        }
        out->slope[k] = 0.f;
        out->trust[k] = 0.f;
        if (sw < 64.f) continue;
        const float mp = sp / sw, mb = sb / sw;
        float cpb = 0.f, cpp = 0.f, cbb = 0.f;
        for (int j = 0; j < hc; ++j) {
            const float w = rows[j].n[k] >= 8.f ? rows[j].n[k] : 0.f;
            if (w == 0.f) continue;
            const float p = DepthClamp01((((float)j + 0.5f) / (float)hc - horizon) / span);
            const float dp = p - mp, db = rows[j].b[k] - mb;
            cpb += w * dp * db;
            cpp += w * dp * dp;
            cbb += w * db * db;
        }
        if (cpp < 1e-6f || cbb < 1e-8f) continue;
        const float slope = cpb / cpp;
        const float r = cpb / std::sqrt(cpp * cbb);
        // Agreement with the cue's physical direction: a trend of the right sign.
        const float dir = r * CueSign(k);
        const float t1 = DepthSmooth(0.35f, 0.8f, dir);
        const float spread = ssp / sw;
        const float snr = 0.5f * (slope < 0.f ? -slope : slope) / (spread + 0.02f);
        const float t2 = DepthSmooth(0.5f, 1.5f, snr);
        out->slope[k] = slope;
        out->trust[k] = ((slope < 0.f ? -slope : slope) < 0.03f) ? 0.f : t1 * t2;
    }
}

// ---------------------------------------------------------------- stage 6

float DepthFuseCell(const DepthCue& cue, float par, float parc, const DepthRow* rows, const DepthCalib& cal, int hc,
                    int j, float horizon, float skyrow, const DepthArgs& a) {
    const float yc = ((float)j + 0.5f) / (float)hc;
    const float span = 1.f - horizon > 0.05f ? 1.f - horizon : 0.05f;
    const float p = DepthClamp01((yc - horizon) / span);
    const float n0 = a.prior * p + (1.f - a.prior) * 0.5f;
    float num = 0.f, den = kW0;
    // Parallax weight 0..1: where it measures, the monocular cues defer — except in the sky (the top-connected
    // smooth bright band), which is far whatever its clouds' vectors say.
    const float skyw = DepthClamp01((skyrow - (float)j) / kSkyRamp);  // 1 well inside the sky, 0 at its boundary
    const float pw = DepthSmooth(0.1f, 0.6f, parc) * (1.f - skyw);
    for (int k = 0; k < kDepthRowCues; ++k) {
        const float gain = k < 3 ? a.atmosphere * (k == 0 ? kGainHaze : (k == 1 ? kGainDetail : kGainSat))
                                 : a.sharpness * kGainSharp;
        const float trust = k == 3 ? 1.f : cal.trust[k];  // sharpness: local contrast, used with a fixed scale
        const float w = gain * trust * cue.c[k] * (1.f - 0.7f * pw);
        if (w <= 0.f) continue;
        float sb = 0.f, sw = 0.f;
        for (int dj = -kRowSmooth; dj <= kRowSmooth; ++dj) {
            const int y = j + dj;
            if (y < 0 || y >= hc) continue;
            sb += rows[y].b[k] * rows[y].n[k];
            sw += rows[y].n[k];
        }
        if (sw < 8.f) continue;
        const float base = sb / sw;
        const float sl = k == 3 ? kSharpScale : cal.slope[k];
        const float mag = (sl < 0.f ? -sl : sl) > kSlopeMin ? (sl < 0.f ? -sl : sl) : kSlopeMin;
        float d = (cue.f[k] - base) / (sl < 0.f ? -mag : mag);
        d = d < -kDevClamp ? -kDevClamp : (d > kDevClamp ? kDevClamp : d);
        num += w * Dead(d);
        den += w;
    }
    const float wp = a.parallax * kGainPar * pw;
    if (wp > 0.f) {
        float d = par - n0;
        num += wp * Dead(d);
        den += wp;
    }
    return DepthClamp01(n0 + num / den);
}

// ---------------------------------------------------------------- stage 7

void DepthGuideH(const PxF* GA, const float* nearv, int wc, int i, int j, int r, float* t4) {
    float sI = 0.f, sII = 0.f, sP = 0.f, sIP = 0.f;
    const int x0 = i - r < 0 ? 0 : i - r, x1 = i + r > wc - 1 ? wc - 1 : i + r;
    for (int x = x0; x <= x1; ++x) {
        const PxF& c = GA[j * wc + x];
        const float I = DepthLuma(c.red, c.green, c.blue) * c.alpha;
        const float p = nearv[j * wc + x];
        sI += I;
        sII += I * I;
        sP += p;
        sIP += I * p;
    }
    t4[0] = sI;
    t4[1] = sII;
    t4[2] = sP;
    t4[3] = sIP;
}

void DepthGuideAB(const float* T, int wc, int hc, int i, int j, int r, float eps, float* a, float* b) {
    float sI = 0.f, sII = 0.f, sP = 0.f, sIP = 0.f;
    const int x0 = i - r < 0 ? 0 : i - r, x1 = i + r > wc - 1 ? wc - 1 : i + r;
    const int y0 = j - r < 0 ? 0 : j - r, y1 = j + r > hc - 1 ? hc - 1 : j + r;
    for (int y = y0; y <= y1; ++y) {
        const float* t = T + 4 * (y * wc + i);
        sI += t[0];
        sII += t[1];
        sP += t[2];
        sIP += t[3];
    }
    const float inv = 1.f / (float)((x1 - x0 + 1) * (y1 - y0 + 1));
    const float mI = sI * inv, mP = sP * inv;
    const float var = sII * inv - mI * mI;
    const float cov = sIP * inv - mI * mP;
    const float aa = cov / ((var > 0.f ? var : 0.f) + eps);
    *a = aa;
    *b = mP - aa * mI;
}

// ---------------------------------------------------------------- stage 8

float DepthApplyValue(const float* ab, int wc, int hc, int cell, float lx, float ly, float Y) {
    const float u = lx / (float)cell - 0.5f, v = ly / (float)cell - 0.5f;
    const float fu = std::floor(u), fv = std::floor(v);
    const float tx = u - fu, ty = v - fv;
    int i0 = (int)fu, j0 = (int)fv;
    int i1 = i0 + 1, j1 = j0 + 1;
    i0 = i0 < 0 ? 0 : (i0 > wc - 1 ? wc - 1 : i0);
    i1 = i1 < 0 ? 0 : (i1 > wc - 1 ? wc - 1 : i1);
    j0 = j0 < 0 ? 0 : (j0 > hc - 1 ? hc - 1 : j0);
    j1 = j1 < 0 ? 0 : (j1 > hc - 1 ? hc - 1 : j1);
    const float* p00 = ab + 2 * (j0 * wc + i0);
    const float* p10 = ab + 2 * (j0 * wc + i1);
    const float* p01 = ab + 2 * (j1 * wc + i0);
    const float* p11 = ab + 2 * (j1 * wc + i1);
    const float a = (1.f - ty) * ((1.f - tx) * p00[0] + tx * p10[0]) + ty * ((1.f - tx) * p01[0] + tx * p11[0]);
    const float b = (1.f - ty) * ((1.f - tx) * p00[1] + tx * p10[1]) + ty * ((1.f - tx) * p01[1] + tx * p11[1]);
    return DepthClamp01(a * Y + b);
}

// ---------------------------------------------------------------- classical backend

namespace {

class ClassicalBackend final : public DepthBackend {
public:
    const char* Name() const override { return "classical multi-cue"; }

    void EstimateWork(const DepthArgs& a, DepthWork& w) const override {
        const DepthGrid& g = w.grid;
        const int wc = g.wc, hc = g.hc, nc = wc * hc;
        w.cue.assign((size_t)nc, DepthCue{});
        for (int j = 0; j < hc; ++j)
            for (int i = 0; i < wc; ++i) DepthCueCell(w.SA.data(), w.SB.data(), wc, hc, i, j, &w.cue[(size_t)j * wc + i]);

        // Stage 4: every adjacent pair of present frames.
        std::vector<float> accN((size_t)nc, 0.f), accW((size_t)nc, 0.f);
        w.pairs_used = 0;
        FlowArgs fa;
        fa.block = kDepthFlowBlock;
        fa.cr = std::min(std::max(a.flow_cr, 1), kFlowMaxCoarse);
        fa.lw = (float)wc;
        fa.lh = (float)hc;
        const int nbx = FlowBlocksX(fa), nby = FlowBlocksY(fa), cw = FlowCoarseW(fa), ch = FlowCoarseH(fa);
        std::vector<int> C0((size_t)cw * ch), C1((size_t)cw * ch);
        std::vector<int> vx((size_t)nbx * nby), vy(vx.size()), ok(vx.size()), sx(vx.size()), sy(vx.size());
        std::vector<float> mx(vx.size()), my(vx.size());
        std::vector<PxF> matched;
        // Pairs (centre, neighbour): the flow is measured with the CENTRE frame as the reference, so the
        // near-ness lands on the current frame's pixels (a pair away from the centre would be displaced by the motion).
        for (int q2 = 0; a.parallax > 0.f && q2 < 2; ++q2) {
            const int k = w.cur + (q2 == 0 ? -1 : 1);
            if (k < 0 || k >= w.n || !w.present[k] || !w.present[w.cur] || a.tw[k] <= 0.f) continue;
            // The neighbour's exposure matched to the centre frame's (a copy: the temporal stage keeps its own).
            float gain = 1.f;
            {
                std::vector<float> r0((size_t)hc), r1((size_t)hc);
                for (int j = 0; j < hc; ++j) {
                    r0[(size_t)j] = DepthLumaRow(w.A[w.cur].data(), wc, j);
                    r1[(size_t)j] = DepthLumaRow(w.A[k].data(), wc, j);
                }
                gain = DepthGainOf(r0.data(), r1.data(), hc);
            }
            matched = w.A[k];
            for (PxF& c : matched) {
                c.red *= gain;
                c.green *= gain;
                c.blue *= gain;
            }
            const ConstView<PxF> v0{w.A[w.cur].data(), wc, hc, (std::ptrdiff_t)(wc * sizeof(PxF))};
            const ConstView<PxF> v1{matched.data(), wc, hc, (std::ptrdiff_t)(wc * sizeof(PxF))};
            FlowCoarse(v0, fa, 0, C0.data());
            FlowCoarse(v1, fa, 1, C1.data());
            for (int bj = 0; bj < nby; ++bj)
                for (int bi = 0; bi < nbx; ++bi) {
                    int cx = 0, cy = 0;
                    FlowCoarseSearch(C0.data(), C1.data(), fa, bi, bj, &cx, &cy);
                    const size_t q = (size_t)bj * nbx + bi;
                    FlowRefine(v0, v1, fa, bi, bj, cx, cy, &vx[q], &vy[q], &ok[q]);
                }
            for (int bj = 0; bj < nby; ++bj)
                for (int bi = 0; bi < nbx; ++bi) {
                    const size_t q = (size_t)bj * nbx + bi;
                    FlowSmoothBlock(vx.data(), vy.data(), ok.data(), nbx, nby, bi, bj, &sx[q], &sy[q]);
                }
            for (int bj = 0; bj < nby; ++bj)
                for (int bi = 0; bi < nbx; ++bi) {
                    const size_t q = (size_t)bj * nbx + bi;
                    DepthParMeanBlock(sx.data(), sy.data(), nbx, nby, bi, bj, &mx[q], &my[q]);
                }
            DepthParStats st;
            DepthParStatsOf(vx.data(), vy.data(), ok.data(), nbx, nbx * nby, &st);
            st.gain = gain;
            w.pair_stats[q2] = st;
            if (st.conf <= 0.f) continue;
            ++w.pairs_used;
            for (int j = 0; j < hc; ++j)
                for (int i = 0; i < wc; ++i) {
                    float nr, cf;
                    DepthParCell(mx.data(), my.data(), ok.data(), nbx, nby, st, i, j, &nr, &cf);
                    accN[(size_t)j * wc + i] += cf * nr;
                    accW[(size_t)j * wc + i] += cf;
                }
        }
        w.par.assign((size_t)nc, 0.f);
        w.parc.assign((size_t)nc, 0.f);
        const float np = w.pairs_used > 0 ? 1.f / (float)w.pairs_used : 0.f;
        for (int q = 0; q < nc; ++q) {
            if (accW[q] > 0.f) w.par[q] = accN[q] / accW[q];
            w.parc[q] = accW[q] * np;
        }

        w.rows.assign((size_t)hc, DepthRow{});
        for (int j = 0; j < hc; ++j) DepthRowOf(w.cue.data(), wc, j, &w.rows[(size_t)j]);
        std::vector<float> skycol((size_t)wc);
        for (int i = 0; i < wc; ++i) skycol[(size_t)i] = DepthSkyColumn(w.SA.data(), w.cue.data(), wc, hc, i);
        w.skyrow = skycol;
        w.horizon = a.horizon >= 0.f ? std::min(a.horizon, kHorizonMax) : DepthHorizonOf(skycol.data(), wc, hc);
        DepthCalibOf(w.rows.data(), hc, w.horizon, &w.calib);
        w.near.assign((size_t)nc, 0.f);
        for (int j = 0; j < hc; ++j)
            for (int i = 0; i < wc; ++i)
                w.near[(size_t)j * wc + i] = DepthFuseCell(w.cue[(size_t)j * wc + i], w.par[(size_t)j * wc + i],
                                                           w.parc[(size_t)j * wc + i], w.rows.data(), w.calib, hc, j,
                                                           w.horizon, skycol[(size_t)i], a);
    }
};

}  // namespace

std::unique_ptr<DepthBackend> MakeClassicalDepthBackend() { return std::make_unique<ClassicalBackend>(); }

// ---------------------------------------------------------------- pipeline

// The window as the stages see it: n and cur inside their ranges, and the current frame always present and
// weighted (a window without its own centre frame, or with weight 0 there, is a caller's slip: the stages then
// read an empty centre frame instead of a null one).
DepthArgs DepthSanitizedWindow(const DepthArgs& a) {
    DepthArgs s = a;
    s.n = a.n < 1 ? 1 : (a.n > kDepthMaxFrames ? kDepthMaxFrames : a.n);
    s.cur = a.cur < 0 ? 0 : (a.cur >= s.n ? s.n - 1 : a.cur);
    if (!(s.tw[s.cur] > 0.f)) s.tw[s.cur] = 1.f;
    return s;
}

void DepthStabilize(const DepthArgs& a, DepthWork& w) {
    const int nc = w.grid.wc * w.grid.hc;
    const PxF* Ap[kDepthMaxFrames] = {};
    const DepthStat* Bp[kDepthMaxFrames] = {};
    for (int k = 0; k < w.n; ++k) {
        if (!w.present[k]) continue;
        Ap[k] = w.A[k].data();
        Bp[k] = w.B[k].data();
    }
    w.SA.assign((size_t)nc, PxF{});
    w.SB.assign((size_t)nc, DepthStat{});
    for (int q = 0; q < nc; ++q) DepthTemporalCell(Ap, Bp, a.tw, w.n, a.cur, a.tsigma, q, &w.SA[q], &w.SB[q]);
}

template <class P>
void DepthAnalyze(const ConstView<P>* frames, const DepthArgs& args, DepthWork& w, const DepthBackend* be) {
    const DepthArgs a = DepthSanitizedWindow(args);
    w.grid = DepthGridFor(a.lw, a.lh);
    const DepthGrid& g = w.grid;
    const int nc = g.wc * g.hc;
    w.n = a.n;
    w.cur = a.cur;
    w.pairs_used = 0;
    for (DepthParStats& ps : w.pair_stats) ps = DepthParStats{};
    for (int k = 0; k < w.n; ++k) {
        // The current frame is always processed (an absent one reads as transparent).
        w.present[k] = k == a.cur || (frames[k].w > 0 && a.tw[k] > 0.f);
        if (!w.present[k]) {
            w.A[k].clear();
            w.B[k].clear();
            continue;
        }
        w.A[k].assign((size_t)nc, PxF{});
        w.B[k].assign((size_t)nc, DepthStat{});
        for (int j = 0; j < g.hc; ++j)
            for (int i = 0; i < g.wc; ++i)
                DepthDownCell(frames[k], (int)a.wx0[k], (int)a.wy0[k], g, i, j, &w.A[k][(size_t)j * g.wc + i],
                              &w.B[k][(size_t)j * g.wc + i]);
    }
    DepthStabilize(a, w);
    if (be)
        be->EstimateWork(a, w);
    else
        ClassicalBackend().EstimateWork(a, w);
}

namespace {

// Cell color -> display gradient for the overlay: blue (far) -> green -> red (near).
inline void Ramp(float t, float* r, float* g, float* b) {
    if (t < 0.5f) {
        const float u = t * 2.f;
        *r = 0.10f + (0.20f - 0.10f) * u;
        *g = 0.25f + (0.85f - 0.25f) * u;
        *b = 0.90f + (0.35f - 0.90f) * u;
    } else {
        const float u = (t - 0.5f) * 2.f;
        *r = 0.20f + (1.00f - 0.20f) * u;
        *g = 0.85f + (0.30f - 0.85f) * u;
        *b = 0.35f + (0.10f - 0.35f) * u;
    }
}

}  // namespace

template <class P, class Q>
void DepthSynthesize(const ConstView<P>& cur, const DepthArgs& a, DepthWork& w, const View<Q>& dst) {
    const DepthGrid& g = w.grid;
    w.gsum.assign((size_t)g.wc * g.hc * 4, 0.f);
    w.ab.assign((size_t)g.wc * g.hc * 2, 0.f);
    for (int j = 0; j < g.hc; ++j)
        for (int i = 0; i < g.wc; ++i)
            DepthGuideH(w.A[w.cur].data(), w.near.data(), g.wc, i, j, a.gr, &w.gsum[4 * ((size_t)j * g.wc + i)]);
    for (int j = 0; j < g.hc; ++j)
        for (int i = 0; i < g.wc; ++i)
            DepthGuideAB(w.gsum.data(), g.wc, g.hc, i, j, a.gr, a.edge, &w.ab[2 * ((size_t)j * g.wc + i)],
                         &w.ab[2 * ((size_t)j * g.wc + i) + 1]);
    for (int y = 0; y < dst.h; ++y) {
        Q* row = dst.row(y);
        for (int x = 0; x < dst.w; ++x) {
            const float lx = a.layer_x0 + (float)x + 0.5f, ly = a.layer_y0 + (float)y + 0.5f;
            const int sx = x + a.origin_x, sy = y + a.origin_y;
            F4 c;
            if (cur.w > 0 && sx >= 0 && sy >= 0 && sx < cur.w && sy < cur.h) c = Traits<P>::load(cur.at(sx, sy));
            const float n = DepthApplyValue(w.ab.data(), g.wc, g.hc, g.cell, lx, ly, PxLuma(c));
            F4 o;
            if (a.show == 1) {
                float r, gg, b;
                Ramp(n, &r, &gg, &b);
                o = F4{c.r + (r - c.r) * 0.55f, c.g + (gg - c.g) * 0.55f, c.b + (b - c.b) * 0.55f, c.a};
            } else {
                const float v = DepthExport(n, a);
                o = F4{v, v, v, 1.f};
            }
            row[x] = Traits<Q>::store(o);
        }
    }
}

template <class P, class Q>
void DepthRender(const ConstView<P>* frames, const DepthArgs& a, const View<Q>& dst, const DepthBackend* be) {
    DepthWork w;
    DepthAnalyze(frames, a, w, be);
    DepthSynthesize(frames[w.cur], a, w, dst);
}

#define MRD_DEPTH_INST(P, Q)                                                                                       \
    template void DepthSynthesize<P, Q>(const ConstView<P>&, const DepthArgs&, DepthWork&, const View<Q>&);          \
    template void DepthRender<P, Q>(const ConstView<P>*, const DepthArgs&, const View<Q>&, const DepthBackend*);
MRD_DEPTH_INST(Px8, Px8)
MRD_DEPTH_INST(Px16, Px16)
MRD_DEPTH_INST(PxF, PxF)
MRD_DEPTH_INST(Px8, PxF)
MRD_DEPTH_INST(Px16, PxF)
#undef MRD_DEPTH_INST
#define MRD_DEPTH_INST(P)                                                                                       \
    template void DepthDownCell<P>(const ConstView<P>&, int, int, const DepthGrid&, int, int, PxF*, DepthStat*); \
    template void DepthAnalyze<P>(const ConstView<P>*, const DepthArgs&, DepthWork&, const DepthBackend*);
MRD_DEPTH_INST(Px8)
MRD_DEPTH_INST(Px16)
MRD_DEPTH_INST(PxF)
#undef MRD_DEPTH_INST

}  // namespace mrd
