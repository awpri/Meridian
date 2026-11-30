/* Shared GPU mirror of the depth estimation engine (mrd/depth.h,
** core/src/depth.cpp). Same statements, same order as the CPU; the integer
** stages (the flow, the histograms, the percentiles) agree exactly, the float
** stages to ulps. One struct (MRD_DEPTH_VALUES) serves every depth kernel; each
** dispatch fills the pitches of its own worlds in slots p0..p3, in the order
** of the kernel's world list.
**
** World layouts (float4 pixels, BGRA like every AE GPU world):
**   F / S (frame, stabilized): 2 wc x hc. x < wc: the cell's mean straight color
**       (.z red, .y green, .x blue) and alpha (.w); x >= wc: luma statistics
**       (.x variance, .y mean |dY| at lag 1, .z at lag 2, .w the weight sum while
**       the temporal accumulator runs).
**   Cue: 3 wc x hc. [0, wc): (.x haze, .y detail, .z sat, .w sharp); [wc, 2 wc): their
**       confidences; [2 wc, 3 wc): the parallax accumulator (.x sum conf x near,
**       .y sum conf, .z pairs counted).
**   Rows: 3 x hc. Pixel 0 the row medians b[0..3], pixel 1 the counts n, pixel 2
**       the interquartile ranges sp.
**   Global: (3 + wc) x 1. Pixel 0 (.x horizon), 1 the slopes, 2 the trusts, 3 + i the sky boundary row of column i (.x).
**   Stats (parallax, per pair): 2 x 1. (gx, gy, ux, uy), (lo, range, conf, sim).
**   Vf / Vs (flow blocks): nbx x nby. Vf (vx, vy, valid); Vs (smoothed vx, vy, valid).
**   Near: wc x hc (.x); AB: wc x hc (.x a, .y b); Sky: wc x 1 (.x the sky boundary row). */
#ifndef MRD_DEPTH_DEVICE_H
#define MRD_DEPTH_DEVICE_H

#define MRD_DEPTH_MAX_CELL 16
#define MRD_DEPTH_BINS 32
#define MRD_DEPTH_PAR_BINS 416
#define MRD_DEPTH_FLOW_BLOCK 8

GF_DEVICE_FUNCTION float MrdDClamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

GF_DEVICE_FUNCTION float MrdDSmooth(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

GF_DEVICE_FUNCTION float MrdDLuma(float r, float g, float b)
{
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

GF_DEVICE_FUNCTION float MrdDDead(float d)
{
    float m = d < 0.0f ? -d : d;
    return d * MrdDSmooth(0.10f, 0.20f, m);
}

/* ------------------------------------------------------------ stage 1 */

/* Cell (i, j) of the frame world (layer coords of its (0, 0): wx, wy): writes the A pixel at x = i and the
** B pixel at x = wc + i of out. */
GF_DEVICE_FUNCTION void MrdDepthDownAt(GF_PTR_READ_ONLY(float4) f, int pitch, int fw, int fh, bool is16f, int wx, int wy,
                                       int lwI, int lhI, int cell, int wc, int i, int j, GF_PTR(float4) out, int outPitch)
{
    int x0 = i * cell;
    int y0 = j * cell;
    int nx = lwI - x0 < cell ? lwI - x0 : cell;
    int ny = lhI - y0 < cell ? lhI - y0 : cell;
    int tx = lwI - x0 < cell + 2 ? lwI - x0 : cell + 2;
    int ty = lhI - y0 < cell + 2 ? lhI - y0 : cell + 2;
    float tile[(MRD_DEPTH_MAX_CELL + 2) * (MRD_DEPTH_MAX_CELL + 2)];
    int kT = MRD_DEPTH_MAX_CELL + 2;
    float sa = 0.0f;
    float sr = 0.0f;
    float sg = 0.0f;
    float sb = 0.0f;
    float sy = 0.0f;
    float syy = 0.0f;
    for (int y = 0; y < ty; ++y)
        for (int x = 0; x < tx; ++x)
        {
            int fx = x0 + x - wx;
            int fy = y0 + y - wy;
            float Y = 0.0f;
            if (fw > 0 && fx >= 0 && fy >= 0 && fx < fw && fy < fh)
            {
                float4 c = ReadFloat4(f, fy * pitch + fx, is16f);
                float al = MrdDClamp01(c.w);
                float r = MrdDClamp01(c.z) * al;
                float gg = MrdDClamp01(c.y) * al;
                float b = MrdDClamp01(c.x) * al;
                Y = MrdDLuma(r, gg, b);
                if (x < nx && y < ny)
                {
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
    float N = (float)(nx * ny);
    float inv = sa > 0.0f ? 1.0f / sa : 0.0f;
    float4 A;
    A.w = sa / N;
    A.z = sr * inv;
    A.y = sg * inv;
    A.x = sb * inv;
    float mean = sy / N;
    float var = syy / N - mean * mean;
    float d1 = 0.0f;
    float d2 = 0.0f;
    int n1 = 0;
    int n2 = 0;
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x)
        {
            float v = tile[y * kT + x];
            if (x + 1 < tx)
            {
                float d = tile[y * kT + x + 1] - v;
                d1 += d < 0.0f ? -d : d;
                ++n1;
            }
            if (y + 1 < ty)
            {
                float d = tile[(y + 1) * kT + x] - v;
                d1 += d < 0.0f ? -d : d;
                ++n1;
            }
            if (x + 2 < tx)
            {
                float d = tile[y * kT + x + 2] - v;
                d2 += d < 0.0f ? -d : d;
                ++n2;
            }
            if (y + 2 < ty)
            {
                float d = tile[(y + 2) * kT + x] - v;
                d2 += d < 0.0f ? -d : d;
                ++n2;
            }
        }
    float4 B;
    B.x = var > 0.0f ? var : 0.0f;
    B.y = n1 > 0 ? d1 / (float)n1 : 0.0f;
    B.z = n2 > 0 ? d2 / (float)n2 : 0.0f;
    B.w = 0.0f;
    WriteFloat4(A, out, j * outPitch + i, is16f);
    WriteFloat4(B, out, j * outPitch + wc + i, is16f);
}

/* ------------------------------------------------------------ stage 2 */

/* One frame's contribution to the temporal accumulator acc (in place) at cell (i, j): first = zero it before
** adding, last = normalize into the stabilized cell afterwards. wt = this frame's weight (0 = absent: only the
** first / last handling runs), isCur = this IS the centre frame (no gate). */
GF_DEVICE_FUNCTION void MrdDepthTemporalAt(GF_PTR_READ_ONLY(float4) fk, int pk, GF_PTR_READ_ONLY(float4) fc, int pc,
                                           GF_PTR(float4) acc, int pa, bool is16f, int wc, int i, int j, float wt,
                                           int isCur, int first, int last, float tsigma)
{
    float4 aA;
    float4 aB;
    if (first != 0)
    {
        aA.x = 0.0f; aA.y = 0.0f; aA.z = 0.0f; aA.w = 0.0f;
        aB.x = 0.0f; aB.y = 0.0f; aB.z = 0.0f; aB.w = 0.0f;
    }
    else
    {
        aA = ReadFloat4(acc, j * pa + i, is16f);
        aB = ReadFloat4(acc, j * pa + wc + i, is16f);
    }
    if (wt > 0.0f)
    {
        float4 c = ReadFloat4(fk, j * pk + i, is16f);
        float4 s = ReadFloat4(fk, j * pk + wc + i, is16f);
        float w = wt;
        if (isCur == 0)
        {
            float4 c0 = ReadFloat4(fc, j * pc + i, is16f);
            float inv2s = 1.0f / (2.0f * tsigma * tsigma);
            float dr = c.z * c.w - c0.z * c0.w;
            float dg = c.y * c.w - c0.y * c0.w;
            float db = c.x * c.w - c0.x * c0.w;
            w = w * exp(-(dr * dr + dg * dg + db * db) * inv2s);
        }
        aB.w += w;
        aA.z += w * c.z;
        aA.y += w * c.y;
        aA.x += w * c.x;
        aA.w += w * c.w;
        aB.x += w * s.x;
        aB.y += w * s.y;
        aB.z += w * s.z;
    }
    if (last != 0)
    {
        float inv = aB.w > 0.0f ? 1.0f / aB.w : 0.0f;
        aA.z = aA.z * inv;
        aA.y = aA.y * inv;
        aA.x = aA.x * inv;
        aA.w = aA.w * inv;
        aB.x = aB.x * inv;
        aB.y = aB.y * inv;
        aB.z = aB.z * inv;
        aB.w = 0.0f;
    }
    WriteFloat4(aA, acc, j * pa + i, is16f);
    WriteFloat4(aB, acc, j * pa + wc + i, is16f);
}

/* ------------------------------------------------------------ stage 3 */

/* The stabilized cell's luma deviation inputs: see mrd/depth.h. Writes f at x = i, c at x = wc + i of cue. */
GF_DEVICE_FUNCTION void MrdDepthCueAt(GF_PTR_READ_ONLY(float4) S, int ps, bool is16f, int wc, int hc, int i, int j,
                                      GF_PTR(float4) cue, int pcu)
{
    float dc = 1.0f;
    float sg1 = 0.0f;
    float ss1 = 0.0f;
    float ss2 = 0.0f;
    float ssat = 0.0f;
    float swt = 0.0f;
    int n9 = 0;
    int n5 = 0;
    for (int dj = -4; dj <= 4; ++dj)
        for (int di = -4; di <= 4; ++di)
        {
            int x = i + di;
            int y = j + dj;
            if (x < 0 || y < 0 || x >= wc || y >= hc) continue;
            float4 c = ReadFloat4(S, y * ps + x, is16f);
            float4 st = ReadFloat4(S, y * ps + wc + x, is16f);
            sg1 += st.y;
            ++n9;
            int ai = di < 0 ? -di : di;
            int aj = dj < 0 ? -dj : dj;
            if (ai <= 3 && aj <= 3)
            {
                float m = c.z < c.y ? c.z : c.y;
                m = m < c.x ? m : c.x;
                m = m * c.w;
                dc = m < dc ? m : dc;
            }
            if (ai <= 2 && aj <= 2)
            {
                ss1 += st.y;
                ss2 += st.z;
                float mx = c.z > c.y ? c.z : c.y;
                mx = mx > c.x ? mx : c.x;
                float mn = c.z < c.y ? c.z : c.y;
                mn = mn < c.x ? mn : c.x;
                float Y = MrdDLuma(c.z, c.y, c.x) * c.w;
                float sat = mx > 1e-4f ? (mx - mn) / mx : 0.0f;
                ssat += sat * Y;
                swt += Y;
                ++n5;
            }
        }
    float d9 = sg1 / (float)n9;
    float g1 = ss1 / (float)n5;
    float g2 = ss2 / (float)n5;
    float4 c0 = ReadFloat4(S, j * ps + i, is16f);
    float Y0 = MrdDLuma(c0.z, c0.y, c0.x) * c0.w;
    float4 f;
    f.x = MrdDClamp01(dc);
    f.y = MrdDClamp01(d9 * 8.0f);
    f.z = swt > 1e-4f ? MrdDClamp01(ssat / swt) : 0.0f;
    f.w = g1 > 1e-4f ? MrdDClamp01(2.0f - g2 / g1) : 0.0f;
    float4 cf;
    cf.x = 1.0f;
    cf.y = MrdDSmooth(0.006f, 0.025f, d9);
    cf.z = MrdDSmooth(0.04f, 0.15f, Y0);
    cf.w = MrdDSmooth(0.008f, 0.04f, g1);
    WriteFloat4(f, cue, j * pcu + i, is16f);
    WriteFloat4(cf, cue, j * pcu + wc + i, is16f);
    /* the parallax accumulator starts empty */
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    WriteFloat4(z, cue, j * pcu + 2 * wc + i, is16f);
}

/* The first row of column i that is not smooth, bright sky; hc when the whole column is. */
GF_DEVICE_FUNCTION float MrdDepthSkyColumnAt(GF_PTR_READ_ONLY(float4) S, int ps, bool is16f, int wc, int hc, int i)
{
    for (int j = 0; j < hc; ++j)
    {
        float sY = 0.0f;
        float sYY = 0.0f;
        int n = 0;
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di)
            {
                int x = i + di;
                int y = j + dj;
                if (x < 0 || y < 0 || x >= wc || y >= hc) continue;
                float4 c = ReadFloat4(S, y * ps + x, is16f);
                float Y = MrdDLuma(c.z, c.y, c.x) * c.w;
                sY += Y;
                sYY += Y * Y;
                ++n;
            }
        float mu = sY / (float)n;
        float v = sYY / (float)n - mu * mu;
        v = v > 0.0f ? v : 0.0f;
        if (!(v < 0.015f * 0.015f && mu > 0.3f)) return (float)j;
    }
    return (float)hc;
}

/* ------------------------------------------------------------ stage 4 */

/* The cells' premultiplied luma summed along row j of a frame world (the first wc pixels of its row j): the
** exposure match's raw material. */
GF_DEVICE_FUNCTION float MrdDepthLumaRowAt(GF_PTR_READ_ONLY(float4) f, int pitch, bool is16f, int wc, int j)
{
    float s = 0.0f;
    for (int i = 0; i < wc; ++i)
    {
        float4 c = ReadFloat4(f, j * pitch + i, is16f);
        s += MrdDLuma(c.z, c.y, c.x) * c.w;
    }
    return s;
}

/* The gain (centre / neighbour) from the two frames' row sums (hc pixels each, .x). One thread. */
GF_DEVICE_FUNCTION float MrdDepthGainRun(GF_PTR_READ_ONLY(float4) rows0, GF_PTR_READ_ONLY(float4) rows1, bool is16f, int hc)
{
    float s0 = 0.0f;
    float s1 = 0.0f;
    for (int j = 0; j < hc; ++j)
    {
        s0 += ReadFloat4(rows0, j, is16f).x;
        s1 += ReadFloat4(rows1, j, is16f).x;
    }
    if (!(s0 > 1e-3f && s1 > 1e-3f)) return 1.0f;
    float g = s0 / s1;
    return g < 0.5f ? 0.5f : (g > 2.0f ? 2.0f : g);
}

/* The 3 x 3 (7 x 7 when the block itself is not valid) median of the valid block vectors, + the block's own
** validity -> (sx, sy, valid, 0). vf = the refined blocks (vx, vy, valid). */
GF_DEVICE_FUNCTION float4 MrdDepthParSmoothAt(GF_PTR_READ_ONLY(float4) vf, int pitch, bool is16f, int nbx, int nby, int bi,
                                              int bj)
{
    float4 o = MrdFlowSmoothAt(vf, pitch, is16f, nbx, nby, bi, bj);
    float4 c = ReadFloat4(vf, bj * pitch + bi, is16f);
    o.z = c.z;
    o.w = 0.0f;
    return o;
}

/* One flow pair's statistics: vf (nbx x nby blocks) -> 2 pixels of st. One thread. */
GF_DEVICE_FUNCTION void MrdDepthParStatsRun(GF_PTR_READ_ONLY(float4) vf, int pv, bool is16f, int nbx, int nby,
                                            GF_PTR(float4) st, int pst)
{
    float4 s0;
    float4 s1;
    s0.x = 0.0f; s0.y = 0.0f; s0.z = 1.0f; s0.w = 0.0f;
    s1.x = 0.0f; s1.y = 1.0f; s1.z = 0.0f; s1.w = 0.0f;
    int nb = nbx * nby;
    int n = 0;
    int hx[105];
    int hy[105];
    for (int k = 0; k < 105; ++k)
    {
        hx[k] = 0;
        hy[k] = 0;
    }
    for (int b = 0; b < nb; ++b)
    {
        float4 v = ReadFloat4(vf, (b / nbx) * pv + (b % nbx), is16f);
        if (v.z == 0.0f) continue;
        int ix = (int)v.x + 52;
        int iy = (int)v.y + 52;
        ++hx[ix < 0 ? 0 : (ix > 104 ? 104 : ix)];
        ++hy[iy < 0 ? 0 : (iy > 104 ? 104 : iy)];
        ++n;
    }
    if (n >= 6)
    {
        int gx = 0;
        int gy = 0;
        int cum = 0;
        for (int k = 0; k < 105; ++k)
        {
            cum += hx[k];
            if (cum > n / 2)
            {
                gx = k - 52;
                break;
            }
        }
        cum = 0;
        for (int k = 0; k < 105; ++k)
        {
            cum += hy[k];
            if (cum > n / 2)
            {
                gy = k - 52;
                break;
            }
        }
        long sxx = 0;
        long sxy = 0;
        long syy = 0;
        int moving = 0;
        long su = 0;
        long sv = 0;
        long suu = 0;
        long svv = 0;
        long srx = 0;
        long sry = 0;
        long srxu = 0;
        long srxv = 0;
        long sryu = 0;
        long sryv = 0;
        for (int b = 0; b < nb; ++b)
        {
            float4 v = ReadFloat4(vf, (b / nbx) * pv + (b % nbx), is16f);
            if (v.z == 0.0f) continue;
            long rx = (long)((int)v.x - gx);
            long ry = (long)((int)v.y - gy);
            sxx += rx * rx;
            sxy += rx * ry;
            syy += ry * ry;
            if (rx * rx + ry * ry >= 1) ++moving;
            long u = (long)(b % nbx);
            long vv = (long)(b / nbx);
            su += u;
            sv += vv;
            suu += u * u;
            svv += vv * vv;
            srx += rx;
            sry += ry;
            srxu += rx * u;
            srxv += rx * vv;
            sryu += ry * u;
            sryv += ry * vv;
        }
        long tr = sxx + syy;
        s0.x = (float)gx;
        s0.y = (float)gy;
        if (tr * 4 >= (long)n)
        {
            int nmov = 0;
            int ncoh = 0;
            for (int b = 0; b < nb; ++b)
            {
                float4 v = ReadFloat4(vf, (b / nbx) * pv + (b % nbx), is16f);
                if (v.z == 0.0f) continue;
                int rx = (int)v.x - gx;
                int ry = (int)v.y - gy;
                if (rx * rx + ry * ry < 1) continue;
                ++nmov;
                int bi = b % nbx;
                int bj = b / nbx;
                int agree = 0;
                for (int dj = -1; dj <= 1; ++dj)
                    for (int di = -1; di <= 1; ++di)
                    {
                        int x = bi + di;
                        int y = bj + dj;
                        if ((di == 0 && dj == 0) || x < 0 || y < 0 || x >= nbx || y >= nb / nbx) continue;
                        float4 q = ReadFloat4(vf, y * pv + x, is16f);
                        if (q.z == 0.0f) continue;
                        int ex = (int)q.x - (int)v.x;
                        int ey = (int)q.y - (int)v.y;
                        if ((ex < 0 ? -ex : ex) <= 1 && (ey < 0 ? -ey : ey) <= 1) ++agree;
                    }
                if (agree >= 2) ++ncoh;
            }
            float coh = nmov > 0 ? (float)ncoh / (float)nmov : 0.0f;
            /* The similarity (zoom + roll) fit: see DepthParStatsOf. Exact integer numerators, a float ratio. */
            long nn = (long)n;
            long cuu = nn * suu - su * su;
            long cvv = nn * svv - sv * sv;
            long pxu = nn * srxu - srx * su;
            long pxv = nn * srxv - srx * sv;
            long pyu = nn * sryu - sry * su;
            long pyv = nn * sryv - sry * sv;
            long etot = nn * tr - (srx * srx + sry * sry);
            long qa = pxu + pyv;
            long qb = pyu - pxv;
            long dd = cuu + cvv;
            float sim = 0.0f;
            if (dd > 0 && etot > 0) sim = ((float)qa * (float)qa + (float)qb * (float)qb) / ((float)dd * (float)etot);
            sim = sim < 0.0f ? 0.0f : (sim > 1.0f ? 1.0f : sim);
            float d = (float)(sxx - syy);
            float e = 2.0f * (float)sxy;
            float root = sqrt(d * d + e * e);
            float rho = 0.5f * ((float)tr + root) / (float)tr;
            float th = 0.5f * atan2(e, d);
            float ux = cos(th);
            float uy = sin(th);
            float ss = 0.0f;
            float sy = 0.0f;
            float ssy = 0.0f;
            float sss = 0.0f;
            float syy2 = 0.0f;
            float m3 = 0.0f;
            for (int b = 0; b < nb; ++b)
            {
                float4 v = ReadFloat4(vf, (b / nbx) * pv + (b % nbx), is16f);
                if (v.z == 0.0f) continue;
                float t = ((float)((int)v.x) - (float)gx) * ux + ((float)((int)v.y) - (float)gy) * uy;
                float row = (float)(b / nbx);
                ss += t;
                sy += row;
                ssy += t * row;
                sss += t * t;
                syy2 += row * row;
                m3 += t * t * t;
            }
            float fn = (float)n;
            float cov = ssy - ss * sy / fn;
            float vs = sss - ss * ss / fn;
            float vy2 = syy2 - sy * sy / fn;
            float corr = (vs > 1e-6f && vy2 > 1e-6f) ? cov / sqrt(vs * vy2) : 0.0f;
            bool flip = (corr > 0.15f || corr < -0.15f) ? corr < 0.0f : m3 < 0.0f;
            if (flip)
            {
                ux = -ux;
                uy = -uy;
            }
            /* The percentiles of the projections: the cumulative 0.25 px histogram with each sample spread over +-0.5 px
            ** (see ParPercentile in core/src/depth.cpp). */
            int hist[MRD_DEPTH_PAR_BINS + 1];
            for (int k = 0; k <= MRD_DEPTH_PAR_BINS; ++k) hist[k] = 0;
            for (int b = 0; b < nb; ++b)
            {
                float4 v = ReadFloat4(vf, (b / nbx) * pv + (b % nbx), is16f);
                if (v.z == 0.0f) continue;
                float t = ((float)((int)v.x) - (float)gx) * ux + ((float)((int)v.y) - (float)gy) * uy;
                int bin = (int)floor((t + 52.0f) * 4.0f);
                bin = bin < 0 ? 0 : (bin > MRD_DEPTH_PAR_BINS - 1 ? MRD_DEPTH_PAR_BINS - 1 : bin);
                ++hist[bin + 1];
            }
            for (int k = 0; k < MRD_DEPTH_PAR_BINS; ++k) hist[k + 1] += hist[k];
            float p10 = 0.0f;
            float p90 = 0.0f;
            float p25 = 0.0f;
            float p75 = 0.0f;
#define MRD_DEPTH_CUM(i) ((i) < 0 ? 0 : ((i) > MRD_DEPTH_PAR_BINS ? n : hist[(i)]))
            for (int qi = 0; qi < 4; ++qi)
            {
                float q = qi == 0 ? 0.05f : (qi == 1 ? 0.25f : (qi == 2 ? 0.75f : 0.95f));
                float t4 = 4.0f * q * (float)n;
                float res = 52.0f;
                int prev = MRD_DEPTH_CUM(-1) + MRD_DEPTH_CUM(0) + MRD_DEPTH_CUM(1) + MRD_DEPTH_CUM(2);
                if ((float)prev >= t4)
                {
                    res = -52.0f;
                }
                else
                {
                    for (int k = 0; k < MRD_DEPTH_PAR_BINS; ++k)
                    {
                        int next = MRD_DEPTH_CUM(k) + MRD_DEPTH_CUM(k + 1) + MRD_DEPTH_CUM(k + 2) + MRD_DEPTH_CUM(k + 3);
                        if ((float)next >= t4)
                        {
                            res = (float)k * 0.25f - 52.0f + 0.25f * (t4 - (float)prev) / (float)(next - prev);
                            break;
                        }
                        prev = next;
                    }
                }
                if (qi == 0) p10 = res;
                else if (qi == 1) p25 = res;
                else if (qi == 2) p75 = res;
                else p90 = res;
            }
#undef MRD_DEPTH_CUM
            float frac = (float)moving / (float)n;
            s0.z = ux;
            s0.w = uy;
            s1.x = p10;
            s1.y = p90 - p10 > 0.25f ? p90 - p10 : 0.25f;
            s1.z = MrdDSmooth(1.5f, 3.5f, p75 - p25) * MrdDSmooth(0.55f, 0.85f, rho) * MrdDSmooth(6.0f, 30.0f, (float)n) *
                   MrdDSmooth(0.25f, 0.5f, frac) * MrdDSmooth(0.45f, 0.75f, coh) * (1.0f - MrdDSmooth(0.4f, 0.7f, sim));
            s1.w = sim;
        }
    }
    WriteFloat4(s0, st, 0, is16f);
    WriteFloat4(s1, st, 1, is16f);
}

/* The mean of the median-filtered block vectors (vs: .x vx, .y vy) over the (2 R + 1)^2 blocks about block (bi, bj), R = 2,
** clipped to the grid -> (mx, my). Sums of small integers: exact, so the CPU's DepthParMeanBlock agrees to the bit. */
GF_DEVICE_FUNCTION float4 MrdDepthParMeanAt(GF_PTR_READ_ONLY(float4) vs, int pv, bool is16f, int nbx, int nby, int bi, int bj)
{
    float ax = 0.0f;
    float ay = 0.0f;
    int n = 0;
    for (int dj = -2; dj <= 2; ++dj)
        for (int di = -2; di <= 2; ++di)
        {
            int x = bi + di;
            int y = bj + dj;
            if (x < 0 || y < 0 || x >= nbx || y >= nby) continue;
            float4 v = ReadFloat4(vs, y * pv + x, is16f);
            ax += v.x;
            ay += v.y;
            ++n;
        }
    float4 o;
    o.x = ax / (float)n;
    o.y = ay / (float)n;
    o.z = 0.0f;
    o.w = 0.0f;
    return o;
}

/* Cell (i, j): this pair's near-ness, accumulated into the cue world's third segment. */
GF_DEVICE_FUNCTION void MrdDepthParCellAt(GF_PTR_READ_ONLY(float4) vs, int pv, GF_PTR_READ_ONLY(float4) st, GF_PTR(float4) cue,
                                          int pcu, bool is16f, int wc, int nbx, int nby, int i, int j)
{
    float4 s0 = ReadFloat4(st, 0, is16f);
    float4 s1 = ReadFloat4(st, 1, is16f);
    if (s1.z <= 0.0f) return;
    /* The block-mean field, interpolated bilinearly at the cell (mrd::DepthParCell). */
    float B = (float)MRD_DEPTH_FLOW_BLOCK;
    float u = ((float)i + 0.5f - 0.5f * B) / B;
    float v = ((float)j + 0.5f - 0.5f * B) / B;
    float fu = floor(u);
    float fv = floor(v);
    float tx = u - fu;
    float ty = v - fv;
    int i0 = (int)fu;
    int j0 = (int)fv;
    int i1 = i0 + 1;
    int j1 = j0 + 1;
    i0 = i0 < 0 ? 0 : (i0 > nbx - 1 ? nbx - 1 : i0);
    i1 = i1 < 0 ? 0 : (i1 > nbx - 1 ? nbx - 1 : i1);
    j0 = j0 < 0 ? 0 : (j0 > nby - 1 ? nby - 1 : j0);
    j1 = j1 < 0 ? 0 : (j1 > nby - 1 ? nby - 1 : j1);
    float4 m00 = MrdDepthParMeanAt(vs, pv, is16f, nbx, nby, i0, j0);
    float4 m10 = MrdDepthParMeanAt(vs, pv, is16f, nbx, nby, i1, j0);
    float4 m01 = MrdDepthParMeanAt(vs, pv, is16f, nbx, nby, i0, j1);
    float4 m11 = MrdDepthParMeanAt(vs, pv, is16f, nbx, nby, i1, j1);
    float vxm = (1.0f - ty) * ((1.0f - tx) * m00.x + tx * m10.x) + ty * ((1.0f - tx) * m01.x + tx * m11.x);
    float vym = (1.0f - ty) * ((1.0f - tx) * m00.y + tx * m10.y) + ty * ((1.0f - tx) * m01.y + tx * m11.y);
    float t = (vxm - s0.x) * s0.z + (vym - s0.y) * s0.w;
    float nr = MrdDClamp01((t - s1.x) / s1.y);
    int bi = i / MRD_DEPTH_FLOW_BLOCK;
    int bj = j / MRD_DEPTH_FLOW_BLOCK;
    bi = bi > nbx - 1 ? nbx - 1 : bi;
    bj = bj > nby - 1 ? nby - 1 : bj;
    float4 own = ReadFloat4(vs, bj * pv + bi, is16f);
    float cf = s1.z * (own.z != 0.0f ? 1.0f : 0.1f);
    float4 acc = ReadFloat4(cue, j * pcu + 2 * wc + i, is16f);
    acc.x += cf * nr;
    acc.y += cf;
    acc.z += 1.0f;
    WriteFloat4(acc, cue, j * pcu + 2 * wc + i, is16f);
}

/* ------------------------------------------------------------ stage 5 */

/* Row j: the medians / counts / interquartile ranges of the four cues -> Rows pixels 0, 1, 2 at row j. */
GF_DEVICE_FUNCTION void MrdDepthRowAt(GF_PTR_READ_ONLY(float4) cue, int pcu, GF_PTR(float4) rows, int pr, bool is16f, int wc,
                                      int j)
{
    float4 b4;
    float4 n4;
    float4 s4;
    for (int k = 0; k < 4; ++k)
    {
        int h[MRD_DEPTH_BINS];
        for (int q = 0; q < MRD_DEPTH_BINS; ++q) h[q] = 0;
        int n = 0;
        for (int i = 0; i < wc; ++i)
        {
            float4 f = ReadFloat4(cue, j * pcu + i, is16f);
            float4 c = ReadFloat4(cue, j * pcu + wc + i, is16f);
            float cv = k == 0 ? c.x : (k == 1 ? c.y : (k == 2 ? c.z : c.w));
            if (cv < 0.5f) continue;
            float fv = k == 0 ? f.x : (k == 1 ? f.y : (k == 2 ? f.z : f.w));
            int b = (int)(MrdDClamp01(fv) * (float)MRD_DEPTH_BINS);
            b = b > MRD_DEPTH_BINS - 1 ? MRD_DEPTH_BINS - 1 : b;
            ++h[b];
            ++n;
        }
        float q0 = 0.0f;
        float q1 = 0.0f;
        float q2 = 0.0f;
        if (n > 0)
        {
            for (int t = 0; t < 3; ++t)
            {
                float target = (0.25f + 0.25f * (float)t) * (float)n;
                float cum = 0.0f;
                float qv = 0.0f;
                for (int b = 0; b < MRD_DEPTH_BINS; ++b)
                {
                    if (h[b] > 0 && cum + (float)h[b] >= target)
                    {
                        qv = ((float)b + (target - cum) / (float)h[b]) / (float)MRD_DEPTH_BINS;
                        break;
                    }
                    cum += (float)h[b];
                }
                if (t == 0) q0 = qv;
                else if (t == 1) q1 = qv;
                else q2 = qv;
            }
        }
        float bm = q1;
        float sp = q2 - q0;
        if (k == 0) { b4.x = bm; n4.x = (float)n; s4.x = sp; }
        else if (k == 1) { b4.y = bm; n4.y = (float)n; s4.y = sp; }
        else if (k == 2) { b4.z = bm; n4.z = (float)n; s4.z = sp; }
        else { b4.w = bm; n4.w = (float)n; s4.w = sp; }
    }
    WriteFloat4(b4, rows, j * pr + 0, is16f);
    WriteFloat4(n4, rows, j * pr + 1, is16f);
    WriteFloat4(s4, rows, j * pr + 2, is16f);
}

GF_DEVICE_FUNCTION float MrdDPick(float4 v, int k)
{
    return k == 0 ? v.x : (k == 1 ? v.y : (k == 2 ? v.z : v.w));
}

/* One thread: the horizon (from the sky columns) and the cues' calibration (from the rows) -> Global. horizonArg
** >= 0 overrides the sky estimate. */
GF_DEVICE_FUNCTION void MrdDepthGlobalRun(GF_PTR_READ_ONLY(float4) sky, int psk, GF_PTR_READ_ONLY(float4) rows, int pr,
                                          GF_PTR(float4) glob, bool is16f, int wc, int hc, float horizonArg)
{
    float horizon = 0.0f;
    if (horizonArg >= 0.0f)
    {
        horizon = horizonArg < 0.7f ? horizonArg : 0.7f;
    }
    else
    {
        int h[1025];
        int nb = hc < 1024 ? hc : 1024;
        for (int q = 0; q <= nb; ++q) h[q] = 0;
        for (int i = 0; i < wc; ++i)
        {
            float col = ReadFloat4(sky, i, is16f).x;
            int b = (int)(col * (float)nb / (float)hc);
            b = b > nb ? nb : b;
            ++h[b];
        }
        int cum = 0;
        int med = 0;
        for (int b = 0; b <= nb; ++b)
        {
            cum += h[b];
            if (cum > wc / 2)
            {
                med = b;
                break;
            }
        }
        if ((float)med >= 0.04f * (float)nb)
        {
            float y = ((float)med + 1.0f) / (float)nb;
            horizon = y > 0.7f ? 0.7f : y;
        }
    }
    float span = 1.0f - horizon > 0.05f ? 1.0f - horizon : 0.05f;
    float4 slope;
    float4 trust;
    slope.x = 0.0f; slope.y = 0.0f; slope.z = 0.0f; slope.w = 0.0f;
    trust.x = 0.0f; trust.y = 0.0f; trust.z = 0.0f; trust.w = 0.0f;
    for (int k = 0; k < 4; ++k)
    {
        float sw = 0.0f;
        float sp = 0.0f;
        float sb = 0.0f;
        float ssp = 0.0f;
        for (int j = 0; j < hc; ++j)
        {
            float nk = MrdDPick(ReadFloat4(rows, j * pr + 1, is16f), k);
            float w = nk >= 8.0f ? nk : 0.0f;
            if (w == 0.0f) continue;
            float p = MrdDClamp01((((float)j + 0.5f) / (float)hc - horizon) / span);
            sw += w;
            sp += w * p;
            sb += w * MrdDPick(ReadFloat4(rows, j * pr + 0, is16f), k);
            ssp += w * MrdDPick(ReadFloat4(rows, j * pr + 2, is16f), k);
        }
        float slopeK = 0.0f;
        float trustK = 0.0f;
        if (sw >= 64.0f)
        {
            float mp = sp / sw;
            float mb = sb / sw;
            float cpb = 0.0f;
            float cpp = 0.0f;
            float cbb = 0.0f;
            for (int j = 0; j < hc; ++j)
            {
                float nk = MrdDPick(ReadFloat4(rows, j * pr + 1, is16f), k);
                float w = nk >= 8.0f ? nk : 0.0f;
                if (w == 0.0f) continue;
                float p = MrdDClamp01((((float)j + 0.5f) / (float)hc - horizon) / span);
                float dp = p - mp;
                float db = MrdDPick(ReadFloat4(rows, j * pr + 0, is16f), k) - mb;
                cpb += w * dp * db;
                cpp += w * dp * dp;
                cbb += w * db * db;
            }
            if (cpp >= 1e-6f && cbb >= 1e-8f)
            {
                float sl = cpb / cpp;
                float r = cpb / sqrt(cpp * cbb);
                float dir = k == 0 ? -r : r;
                float t1 = MrdDSmooth(0.35f, 0.8f, dir);
                float spread = ssp / sw;
                float asl = sl < 0.0f ? -sl : sl;
                float snr = 0.5f * asl / (spread + 0.02f);
                float t2 = MrdDSmooth(0.5f, 1.5f, snr);
                slopeK = sl;
                trustK = asl < 0.03f ? 0.0f : t1 * t2;
            }
        }
        if (k == 0) { slope.x = slopeK; trust.x = trustK; }
        else if (k == 1) { slope.y = slopeK; trust.y = trustK; }
        else if (k == 2) { slope.z = slopeK; trust.z = trustK; }
        else { slope.w = slopeK; trust.w = trustK; }
    }
    float4 g0;
    g0.x = horizon; g0.y = 0.0f; g0.z = 0.0f; g0.w = 0.0f;
    WriteFloat4(g0, glob, 0, is16f);
    WriteFloat4(slope, glob, 1, is16f);
    WriteFloat4(trust, glob, 2, is16f);
    /* the sky boundary rows go along for the fuse pass (which has no world left for them) */
    for (int i = 0; i < wc; ++i)
    {
        float4 sc;
        sc.x = ReadFloat4(sky, i, is16f).x; sc.y = 0.0f; sc.z = 0.0f; sc.w = 0.0f;
        WriteFloat4(sc, glob, 3 + i, is16f);
    }
}

/* ------------------------------------------------------------ stage 6 */

GF_DEVICE_FUNCTION float MrdDepthFuseAt(GF_PTR_READ_ONLY(float4) cue, int pcu, GF_PTR_READ_ONLY(float4) rows, int pr,
                                        GF_PTR_READ_ONLY(float4) glob, bool is16f, int wc, int hc, int i, int j,
                                        float prior, float atmosphere, float sharpness, float parallax)
{
    float horizon = ReadFloat4(glob, 0, is16f).x;
    float4 slope = ReadFloat4(glob, 1, is16f);
    float4 trust = ReadFloat4(glob, 2, is16f);
    float4 f = ReadFloat4(cue, j * pcu + i, is16f);
    float4 c = ReadFloat4(cue, j * pcu + wc + i, is16f);
    float4 pa = ReadFloat4(cue, j * pcu + 2 * wc + i, is16f);
    float par = pa.y > 0.0f ? pa.x / pa.y : 0.0f;
    float parc = pa.z > 0.0f ? pa.y / pa.z : 0.0f;
    float yc = ((float)j + 0.5f) / (float)hc;
    float span = 1.0f - horizon > 0.05f ? 1.0f - horizon : 0.05f;
    float p = MrdDClamp01((yc - horizon) / span);
    float n0 = prior * p + (1.0f - prior) * 0.5f;
    float num = 0.0f;
    float den = 1.0f;
    float skyw = MrdDClamp01((ReadFloat4(glob, 3 + i, is16f).x - (float)j) / 3.0f);
    float pw = MrdDSmooth(0.1f, 0.6f, parc) * (1.0f - skyw);
    for (int k = 0; k < 4; ++k)
    {
        float gain = k < 3 ? atmosphere * (k == 0 ? 1.0f : (k == 1 ? 0.8f : 0.3f)) : sharpness * 0.5f;
        float tr = k == 3 ? 1.0f : MrdDPick(trust, k);
        float w = gain * tr * MrdDPick(c, k) * (1.0f - 0.7f * pw);
        if (w <= 0.0f) continue;
        float sb = 0.0f;
        float sw = 0.0f;
        for (int dj = -3; dj <= 3; ++dj)
        {
            int y = j + dj;
            if (y < 0 || y >= hc) continue;
            float nk = MrdDPick(ReadFloat4(rows, y * pr + 1, is16f), k);
            sb += MrdDPick(ReadFloat4(rows, y * pr + 0, is16f), k) * nk;
            sw += nk;
        }
        if (sw < 8.0f) continue;
        float base = sb / sw;
        float sl = k == 3 ? 0.8f : MrdDPick(slope, k);
        float asl = sl < 0.0f ? -sl : sl;
        float mag = asl > 0.2f ? asl : 0.2f;
        float d = (MrdDPick(f, k) - base) / (sl < 0.0f ? -mag : mag);
        d = d < -0.5f ? -0.5f : (d > 0.5f ? 0.5f : d);
        num += w * MrdDDead(d);
        den += w;
    }
    float wp = parallax * 9.0f * pw;
    if (wp > 0.0f)
    {
        float d = par - n0;
        num += wp * MrdDDead(d);
        den += wp;
    }
    return MrdDClamp01(n0 + num / den);
}

/* ------------------------------------------------------------ stage 7 */

/* Cell (i, j): the horizontal window sums (sum I, sum I^2, sum p, sum I p) of the guide (the frame's own cell luma,
** the F world's A part) and the near-ness over i - r .. i + r. */
GF_DEVICE_FUNCTION float4 MrdDepthGuideHAt(GF_PTR_READ_ONLY(float4) F, int pf, GF_PTR_READ_ONLY(float4) nearW, int pn,
                                           bool is16f, int wc, int i, int j, int r)
{
    float sI = 0.0f;
    float sII = 0.0f;
    float sP = 0.0f;
    float sIP = 0.0f;
    int x0 = i - r < 0 ? 0 : i - r;
    int x1 = i + r > wc - 1 ? wc - 1 : i + r;
    for (int x = x0; x <= x1; ++x)
    {
        float4 c = ReadFloat4(F, j * pf + x, is16f);
        float I = MrdDLuma(c.z, c.y, c.x) * c.w;
        float p = ReadFloat4(nearW, j * pn + x, is16f).x;
        sI += I;
        sII += I * I;
        sP += p;
        sIP += I * p;
    }
    float4 o;
    o.x = sI;
    o.y = sII;
    o.z = sP;
    o.w = sIP;
    return o;
}

/* Cell (i, j): the vertical sums of the horizontal ones over j - r .. j + r -> the guided filter's (a, b). */
GF_DEVICE_FUNCTION float4 MrdDepthGuideABAt(GF_PTR_READ_ONLY(float4) T, int pt, bool is16f, int wc, int hc, int i, int j,
                                            int r, float eps)
{
    float sI = 0.0f;
    float sII = 0.0f;
    float sP = 0.0f;
    float sIP = 0.0f;
    int x0 = i - r < 0 ? 0 : i - r;
    int x1 = i + r > wc - 1 ? wc - 1 : i + r;
    int y0 = j - r < 0 ? 0 : j - r;
    int y1 = j + r > hc - 1 ? hc - 1 : j + r;
    for (int y = y0; y <= y1; ++y)
    {
        float4 t = ReadFloat4(T, y * pt + i, is16f);
        sI += t.x;
        sII += t.y;
        sP += t.z;
        sIP += t.w;
    }
    float inv = 1.0f / (float)((x1 - x0 + 1) * (y1 - y0 + 1));
    float mI = sI * inv;
    float mP = sP * inv;
    float var = sII * inv - mI * mI;
    float cov = sIP * inv - mI * mP;
    float aa = cov / ((var > 0.0f ? var : 0.0f) + eps);
    float4 o;
    o.x = aa;
    o.y = mP - aa * mI;
    o.z = 0.0f;
    o.w = 0.0f;
    return o;
}

/* ------------------------------------------------------------ stage 8 */

GF_DEVICE_FUNCTION float MrdDepthApplyAt(GF_PTR_READ_ONLY(float4) ab, int pab, bool is16f, int wc, int hc, int cell,
                                         float lx, float ly, float Y)
{
    float u = lx / (float)cell - 0.5f;
    float v = ly / (float)cell - 0.5f;
    float fu = floor(u);
    float fv = floor(v);
    float tx = u - fu;
    float ty = v - fv;
    int i0 = (int)fu;
    int j0 = (int)fv;
    int i1 = i0 + 1;
    int j1 = j0 + 1;
    i0 = i0 < 0 ? 0 : (i0 > wc - 1 ? wc - 1 : i0);
    i1 = i1 < 0 ? 0 : (i1 > wc - 1 ? wc - 1 : i1);
    j0 = j0 < 0 ? 0 : (j0 > hc - 1 ? hc - 1 : j0);
    j1 = j1 < 0 ? 0 : (j1 > hc - 1 ? hc - 1 : j1);
    float4 p00 = ReadFloat4(ab, j0 * pab + i0, is16f);
    float4 p10 = ReadFloat4(ab, j0 * pab + i1, is16f);
    float4 p01 = ReadFloat4(ab, j1 * pab + i0, is16f);
    float4 p11 = ReadFloat4(ab, j1 * pab + i1, is16f);
    float a = (1.0f - ty) * ((1.0f - tx) * p00.x + tx * p10.x) + ty * ((1.0f - tx) * p01.x + tx * p11.x);
    float b = (1.0f - ty) * ((1.0f - tx) * p00.y + tx * p10.y) + ty * ((1.0f - tx) * p01.y + tx * p11.y);
    return MrdDClamp01(a * Y + b);
}

/* The exported pixel at dst (x, y): src = the current frame (guide luma, overlay). */
GF_DEVICE_FUNCTION float4 MrdDepthPixelAt(GF_PTR_READ_ONLY(float4) ab, int pab, GF_PTR_READ_ONLY(float4) src, int psrc,
                                          int srcW, int srcH, bool is16f, int wc, int hc, int cell, int x, int y, int offX,
                                          int offY, float layerX0, float layerY0, int show, int nearIsWhite, float contrast,
                                          float gamma)
{
    float lx = layerX0 + (float)x + 0.5f;
    float ly = layerY0 + (float)y + 0.5f;
    int sx = x + offX;
    int sy = y + offY;
    float4 c;
    c.x = 0.0f; c.y = 0.0f; c.z = 0.0f; c.w = 0.0f;
    if (srcW > 0 && sx >= 0 && sy >= 0 && sx < srcW && sy < srcH) c = ReadFloat4(src, sy * psrc + sx, is16f);
    float al = MrdDClamp01(c.w);
    float Y = MrdDLuma(MrdDClamp01(c.z) * al, MrdDClamp01(c.y) * al, MrdDClamp01(c.x) * al);
    float n = MrdDepthApplyAt(ab, pab, is16f, wc, hc, cell, lx, ly, Y);
    float4 o;
    if (show == 1)
    {
        float r;
        float g;
        float b;
        if (n < 0.5f)
        {
            float u = n * 2.0f;
            r = 0.10f + (0.20f - 0.10f) * u;
            g = 0.25f + (0.85f - 0.25f) * u;
            b = 0.90f + (0.35f - 0.90f) * u;
        }
        else
        {
            float u = (n - 0.5f) * 2.0f;
            r = 0.20f + (1.00f - 0.20f) * u;
            g = 0.85f + (0.30f - 0.85f) * u;
            b = 0.35f + (0.10f - 0.35f) * u;
        }
        o.z = c.z + (r - c.z) * 0.55f;
        o.y = c.y + (g - c.y) * 0.55f;
        o.x = c.x + (b - c.x) * 0.55f;
        o.w = c.w;
    }
    else
    {
        float v = MrdDClamp01(n);
        v = MrdDClamp01((v - 0.5f) * contrast + 0.5f);
        if (gamma != 1.0f) v = pow(v, gamma);
        v = nearIsWhite != 0 ? v : 1.0f - v;
        o.x = v; o.y = v; o.z = v; o.w = 1.0f;
    }
    return o;
}

/* MUST match mrd::MrdDepthValues. One struct for every depth kernel; p0..p3 = the pitches of the dispatch's
** worlds in order. */
#define MRD_DEPTH_VALUES \
    ((int)(inP0))((int)(inP1))((int)(inP2))((int)(inP3))((int)(in16f))((int)(inWc))((int)(inHc))((int)(inCell)) \
    ((int)(inLwI))((int)(inLhI))((int)(inFw))((int)(inFh))((int)(inWx))((int)(inWy))((int)(inNbx))((int)(inNby)) \
    ((int)(inIsCur))((int)(inFirst))((int)(inLast))((int)(inGr))((int)(inShow))((int)(inNearIsWhite)) \
    ((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inSrcW))((int)(inSrcH)) \
    ((float)(inWt))((float)(inTsigma))((float)(inPrior))((float)(inAtmosphere))((float)(inSharpness))((float)(inParallax)) \
    ((float)(inHorizon))((float)(inEdge))((float)(inContrast))((float)(inGamma))((float)(inLayerX0))((float)(inLayerY0))

#endif  /* MRD_DEPTH_DEVICE_H */
