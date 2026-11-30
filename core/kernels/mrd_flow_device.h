/* Shared GPU mirror of the block-matching motion field (mrd/flow.h,
** core/src/flow.cpp): MrdFlowDown (coarse images), MrdFlowCoarse (per block:
** the coarse search), MrdFlowRefine (the fine search + validity), MrdFlowSmooth
** (3 x 3 median) and MrdFlowField (the per-pixel interpolation); the kernels call
** the *At functions below — one thread
** each per coarse pixel / block / block / block / dst pixel. Same statements,
** same order as the CPU; everything but the field is integer arithmetic stored
** exactly as floats. Block-level worlds hold (vx, vy, valid) in (.x, .y, .z);
** the flow plane holds the vector in (.z red, .y green) like the CPU's PxF. */
#ifndef MRD_FLOW_DEVICE_H
#define MRD_FLOW_DEVICE_H

GF_DEVICE_FUNCTION int MrdFlowQ(float4 c)
{
    float v = (0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x) * c.w;
    v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    return (int)(v * 255.0f + 0.5f);
}

GF_DEVICE_FUNCTION int MrdFlowTap(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, bool is16f, int fx, int fy)
{
    if (w <= 0 || fx < 0 || fy < 0 || fx >= w || fy >= h) return 0;
    return MrdFlowQ(ReadFloat4(img, fy * pitch + fx, is16f));
}

/* Coarse pixel (cx, cy) of the frame whose world (0, 0) sits at layer (wx, wy). */
GF_DEVICE_FUNCTION float MrdFlowCoarseAt(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, bool is16f, int wx,
                                         int wy, int cx, int cy)
{
    int s = 0;
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) s += MrdFlowTap(img, pitch, w, h, is16f, cx * 4 + i - wx, cy * 4 + j - wy);
    return (float)((s + 8) >> 4);
}

GF_DEVICE_FUNCTION int MrdFlowC(GF_PTR_READ_ONLY(float4) c, int pitch, int cw, int ch, bool is16f, int x, int y)
{
    if (x < 0 || y < 0 || x >= cw || y >= ch) return 0;
    return (int)ReadFloat4(c, y * pitch + x, is16f).x;
}

/* Block (bi, bj)'s coarse vector -> (vx, vy, 0, 0). */
GF_DEVICE_FUNCTION float4 MrdFlowCoarseSearch(GF_PTR_READ_ONLY(float4) c0, GF_PTR_READ_ONLY(float4) c1, int pitch,
                                              bool is16f, int cw, int ch, int block, int cr, int bi, int bj)
{
    int b4 = block / 4;
    int g = b4 / 2;
    int best = 0x7fffffff;
    int bx = 0;
    int by = 0;
    for (int dy = -cr; dy <= cr; ++dy)
        for (int dx = -cr; dx <= cr; ++dx)
        {
            int sad = 0;
            for (int j = -g; j < b4 + g; ++j)
                for (int i = -g; i < b4 + g; ++i)
                {
                    int x = bi * b4 + i;
                    int y = bj * b4 + j;
                    int q0 = MrdFlowC(c0, pitch, cw, ch, is16f, x, y);
                    int q1 = MrdFlowC(c1, pitch, cw, ch, is16f, x + dx, y + dy);
                    sad += q0 > q1 ? q0 - q1 : q1 - q0;
                }
            int cost = sad * 16 + dx * dx + dy * dy;
            if (cost < best)
            {
                best = cost;
                bx = dx;
                by = dy;
            }
        }
    float4 o;
    o.x = (float)bx;
    o.y = (float)by;
    o.z = 0.0f;
    o.w = 0.0f;
    return o;
}

/* Block (bi, bj)'s fine vector and validity -> (vx, vy, valid, 0). wx0, wy0 / wx1, wy1: the frames' world
** origins in layer coords; lwI, lhI: the layer's size (render px, rounded up). */
GF_DEVICE_FUNCTION float4 MrdFlowRefineAt(GF_PTR_READ_ONLY(float4) f0, int pitch0, int w0, int h0,
                                        GF_PTR_READ_ONLY(float4) f1, int pitch1, int w1, int h1, bool is16f, int wx0,
                                        int wy0, int wx1, int wy1, int lwI, int lhI, int block, int cvx, int cvy,
                                        int bi, int bj)
{
    int B = block;
    long ta = 0;
    long tb = 0;
    long tc = 0;
    int cnt = 0;
    for (int j = 0; j < B; ++j)
        for (int i = 0; i < B; ++i)
        {
            int px = bi * B + i;
            int py = bj * B + j;
            if (px >= lwI || py >= lhI) continue;
            int gx = MrdFlowTap(f0, pitch0, w0, h0, is16f, px + 1 - wx0, py - wy0) -
                     MrdFlowTap(f0, pitch0, w0, h0, is16f, px - 1 - wx0, py - wy0);
            int gy = MrdFlowTap(f0, pitch0, w0, h0, is16f, px - wx0, py + 1 - wy0) -
                     MrdFlowTap(f0, pitch0, w0, h0, is16f, px - wx0, py - 1 - wy0);
            ta += (long)(gx * gx);
            tb += (long)(gx * gy);
            tc += (long)(gy * gy);
            ++cnt;
        }
    long tr = ta + tc;
    long det = ta * tc - tb * tb;
    float4 o;
    o.w = 0.0f;
    if (cnt == 0 || tr < 16L * (long)cnt || det * 21L < tr * tr)
    {
        o.x = 0.0f;
        o.y = 0.0f;
        o.z = 0.0f;
        return o;
    }
    int best = 0x7fffffff;
    int bx = 0;
    int by = 0;
    int ncen = (cvx != 0 || cvy != 0) ? 2 : 1;
    for (int cen = 0; cen < ncen; ++cen)
        for (int ry = -3; ry <= 3; ++ry)
            for (int rx = -3; rx <= 3; ++rx)
            {
                int tx = (cen == 0 ? cvx * 4 : 0) + rx;
                int ty = (cen == 0 ? cvy * 4 : 0) + ry;
                int sad = 0;
                for (int j = 0; j < B; ++j)
                    for (int i = 0; i < B; ++i)
                    {
                        int px = bi * B + i;
                        int py = bj * B + j;
                        if (px >= lwI || py >= lhI) continue;
                        int q0 = MrdFlowTap(f0, pitch0, w0, h0, is16f, px - wx0, py - wy0);
                        int q1 = MrdFlowTap(f1, pitch1, w1, h1, is16f, px + tx - wx1, py + ty - wy1);
                        sad += q0 > q1 ? q0 - q1 : q1 - q0;
                    }
                int cost = sad * 16 + tx * tx + ty * ty;
                if (cost < best)
                {
                    best = cost;
                    bx = tx;
                    by = ty;
                }
            }
    o.x = (float)bx;
    o.y = (float)by;
    o.z = 1.0f;
    return o;
}

/* Block (bi, bj)'s median of the measurable blocks within 1 block (3 x 3; 3 blocks, 7 x 7, when the block
** itself is not measurable) -> (sx, sy, 0, 0). */
GF_DEVICE_FUNCTION float4 MrdFlowSmoothAt(GF_PTR_READ_ONLY(float4) vf, int pitch, bool is16f, int nbx, int nby, int bi,
                                          int bj)
{
    int R = ReadFloat4(vf, bj * pitch + bi, is16f).z != 0.0f ? 1 : 3;
    int ax[49];
    int ay[49];
    int n = 0;
    for (int j = -R; j <= R; ++j)
        for (int i = -R; i <= R; ++i)
        {
            int x = bi + i;
            int y = bj + j;
            if (x < 0 || y < 0 || x >= nbx || y >= nby) continue;
            float4 v = ReadFloat4(vf, y * pitch + x, is16f);
            if (v.z == 0.0f) continue;
            ax[n] = (int)v.x;
            ay[n] = (int)v.y;
            ++n;
        }
    for (int i = 1; i < n; ++i)
    {
        int t = ax[i];
        int j = i - 1;
        while (j >= 0 && ax[j] > t)
        {
            ax[j + 1] = ax[j];
            --j;
        }
        ax[j + 1] = t;
        int u = ay[i];
        int k = i - 1;
        while (k >= 0 && ay[k] > u)
        {
            ay[k + 1] = ay[k];
            --k;
        }
        ay[k + 1] = u;
    }
    float4 o;
    o.x = n > 0 ? (float)ax[n / 2] : 0.0f;
    o.y = n > 0 ? (float)ay[n / 2] : 0.0f;
    o.z = 0.0f;
    o.w = 0.0f;
    return o;
}

/* The pixel at layer coords (lx, ly): the bilinear interpolation of the smoothed block vectors ->
** the flow plane's pixel (vx in .z, vy in .y, alpha 1). */
GF_DEVICE_FUNCTION float4 MrdFlowFieldAt(GF_PTR_READ_ONLY(float4) vs, int pitch, bool is16f, int nbx, int nby, int block,
                                       float lx, float ly)
{
    float B = (float)block;
    float u = (lx - 0.5f * B) / B;
    float v = (ly - 0.5f * B) / B;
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
    float4 v00 = ReadFloat4(vs, j0 * pitch + i0, is16f);
    float4 v10 = ReadFloat4(vs, j0 * pitch + i1, is16f);
    float4 v01 = ReadFloat4(vs, j1 * pitch + i0, is16f);
    float4 v11 = ReadFloat4(vs, j1 * pitch + i1, is16f);
    float4 o;
    o.z = (1.0f - ty) * ((1.0f - tx) * v00.x + tx * v10.x) + ty * ((1.0f - tx) * v01.x + tx * v11.x);
    o.y = (1.0f - ty) * ((1.0f - tx) * v00.y + tx * v10.y) + ty * ((1.0f - tx) * v01.y + tx * v11.y);
    o.x = 0.0f;
    o.w = 1.0f;
    return o;
}

/* MUST match mrd::MrdFlowValues. One struct for all five flow kernels. */
#define MRD_FLOW_VALUES \
    ((int)(inPitch0))((int)(inPitch1))((int)(inPitchC))((int)(inPitchV))((int)(inPitchO))((int)(in16f)) \
    ((int)(inW0))((int)(inH0))((int)(inW1))((int)(inH1))((int)(inCw))((int)(inCh))((int)(inNbx))((int)(inNby)) \
    ((int)(inBlock))((int)(inCr))((int)(inLwI))((int)(inLhI))((int)(inWx0))((int)(inWy0))((int)(inWx1))((int)(inWy1)) \
    ((int)(inDstW))((int)(inDstH))((float)(inLayerX0))((float)(inLayerY0))

#endif  /* MRD_FLOW_DEVICE_H */
