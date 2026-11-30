/* Shared GPU mirror of the color-op engine (core/src/colorops.cpp,
** mrd/colorops.h). Statement-for-statement with the CPU version using the
** same scalar locals (r, g, b, al); GPU pixels are BGRA (.x b .y g .z r .w a).
** Change both together. Include after mrd_noise_device.h. */
#ifndef MRD_COLOROPS_DEVICE_H
#define MRD_COLOROPS_DEVICE_H

#include "mrd_colorspace_device.h"

GF_DEVICE_FUNCTION float MrdOpClamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

GF_DEVICE_FUNCTION float MrdOpSmooth(float e0, float e1, float x)
{
    if (e1 <= e0) return x < e0 ? 0.0f : 1.0f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

GF_DEVICE_FUNCTION float MrdOpSignedPow(float x, float e)
{
    return x > 0.0f ? pow(x, e) : (x < 0.0f ? -pow(-x, e) : 0.0f);
}

GF_DEVICE_FUNCTION float MrdOpShuffle(int s, float r, float g, float b, float a, float y)
{
    if (s == 1) return r;
    if (s == 2) return g;
    if (s == 3) return b;
    if (s == 4) return a;
    if (s == 5) return y;
    if (s == 6) return 0.0f;
    if (s == 7) return 1.0f;
    if (s == 8) return 1.0f - r;
    if (s == 9) return 1.0f - g;
    if (s == 10) return 1.0f - b;
    if (s == 11) return 1.0f - a;
    return 1.0f - y;
}

GF_DEVICE_FUNCTION float4 MrdColorOpPixel(float4 px, float lx, float ly, float invDsx, float invDsy,
                                     int op, int i0, int i1, int i2, int i3, unsigned int salt,
                                     float p0, float p1, float p2, float p3, float p4, float p5,
                                     float p6, float p7, float p8, float p9, float p10, float p11,
                                     float p12, float p13, float p14, float p15)
{
    float p[16] = {p0, p1, p2, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15};
    float kCb = 1.8556f;
    float kCr = 1.5748f;
    float kTwoPi = 6.28318530717958647692f;
    float r = px.z;
    float g = px.y;
    float b = px.x;
    float al = px.w;
    float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    if (op == 1)
    {
        r = MrdOpSignedPow(r, p[0]);
        g = MrdOpSignedPow(g, p[1]);
        b = MrdOpSignedPow(b, p[2]);
    }
    else if (op == 2)
    {
        float orr = r;
        float og = g;
        float ob = b;
        float oa = al;
        int m = i0;
        if (m == 1 || m == 8)
        {
            orr = 1.0f - r;
            og = 1.0f - g;
            ob = 1.0f - b;
        }
        else if (m == 2) { orr = 1.0f - r; }
        else if (m == 3) { og = 1.0f - g; }
        else if (m == 4) { ob = 1.0f - b; }
        else if (m == 6)
        {
            float d = 1.0f - 2.0f * y;
            orr = r + d;
            og = g + d;
            ob = b + d;
        }
        else if (m == 7)
        {
            orr = 2.0f * y - r;
            og = 2.0f * y - g;
            ob = 2.0f * y - b;
        }
        if (m == 5 || m == 8) oa = 1.0f - al;
        r = r + (orr - r) * p[0];
        g = g + (og - g) * p[0];
        b = b + (ob - b) * p[0];
        al = al + (oa - al) * p[0];
    }
    else if (op == 3)
    {
        float cb = (b - y) / kCb * p[0];
        float cr = (r - y) / kCr * p[0];
        float m2 = cb * cb + cr * cr;
        if (m2 > p[1] * p[1])
        {
            float s = p[1] / sqrt(m2);
            cb = cb * s;
            cr = cr * s;
        }
        float yy = y * p[2];
        if (i0) yy = yy < p[3] ? p[3] : (yy > p[4] ? p[4] : yy);
        r = yy + kCr * cr;
        b = yy + kCb * cb;
        g = (yy - 0.2126f * r - 0.0722f * b) / 0.7152f;
    }
    else if (op == 4)
    {
        float t = MrdOpClamp01(y);
        float tr = p[0] + (p[3] - p[0]) * t;
        float tg = p[1] + (p[4] - p[1]) * t;
        float tb = p[2] + (p[5] - p[2]) * t;
        if (i0)
        {
            float d = y - (0.2126f * tr + 0.7152f * tg + 0.0722f * tb);
            tr = tr + d;
            tg = tg + d;
            tb = tb + d;
        }
        r = r + (tr - r) * p[6];
        g = g + (tg - g) * p[6];
        b = b + (tb - b) * p[6];
    }
    else if (op == 5)
    {
        float sr = r;
        float sg = g;
        float sb = b;
        float sa = al;
        r = MrdOpShuffle(i0, sr, sg, sb, sa, y) * p[0] + p[4];
        g = MrdOpShuffle(i1, sr, sg, sb, sa, y) * p[1] + p[5];
        b = MrdOpShuffle(i2, sr, sg, sb, sa, y) * p[2] + p[6];
        al = MrdOpShuffle(i3, sr, sg, sb, sa, y) * p[3] + p[7];
    }
    else if (op == 6)
    {
        float mr = p[0] * r + p[1] * g + p[2] * b + p[3];
        float mg = p[4] * r + p[5] * g + p[6] * b + p[7];
        float mb = p[8] * r + p[9] * g + p[10] * b + p[11];
        r = r + (mr - r) * p[12];
        g = g + (mg - g) * p[12];
        b = b + (mb - b) * p[12];
    }
    else if (op == 7)
    {
        float s = p[0] - 1.0f;
        float d = 0.0f;
        if (p[1] > 0.0f)
        {
            unsigned int ix = (unsigned int)(int)floor(lx * invDsx);
            unsigned int iy = (unsigned int)(int)floor(ly * invDsy);
            d = (MrdHash01(ix, iy, salt) - 0.5f) * p[1];
        }
        if (i0 == 2)
        {
            float q = floor(y * s + 0.5f + d) / s;
            float dy = q - y;
            r = r + dy;
            g = g + dy;
            b = b + dy;
        }
        else
        {
            r = floor(r * s + 0.5f + d) / s;
            g = floor(g * s + 0.5f + d) / s;
            b = floor(b * s + 0.5f + d) / s;
        }
    }
    else if (op == 8)
    {
        float lo = p[0] - p[1];
        float hi = p[0] + p[1];
        if (i0 == 2)
        {
            float m = MrdOpSmooth(lo, hi, y);
            r = r + (1.0f - 2.0f * r) * m;
            g = g + (1.0f - 2.0f * g) * m;
            b = b + (1.0f - 2.0f * b) * m;
        }
        else
        {
            r = r + (1.0f - 2.0f * r) * MrdOpSmooth(lo, hi, r);
            g = g + (1.0f - 2.0f * g) * MrdOpSmooth(lo, hi, g);
            b = b + (1.0f - 2.0f * b) * MrdOpSmooth(lo, hi, b);
        }
    }
    else if (op == 9)
    {
        float h = y * p[0] + p[1];
        h = h - floor(h);
        float x = h * 6.0f - 3.0f;
        float hr = MrdOpClamp01((x < 0.0f ? -x : x) - 1.0f);
        x = h * 6.0f - 2.0f;
        float hg = MrdOpClamp01(2.0f - (x < 0.0f ? -x : x));
        x = h * 6.0f - 4.0f;
        float hb = MrdOpClamp01(2.0f - (x < 0.0f ? -x : x));
        float v = i0 ? MrdOpClamp01(y) : 1.0f;
        float pr = v * (1.0f + (hr - 1.0f) * p[2]);
        float pg = v * (1.0f + (hg - 1.0f) * p[2]);
        float pb = v * (1.0f + (hb - 1.0f) * p[2]);
        r = r + (pr - r) * p[3];
        g = g + (pg - g) * p[3];
        b = b + (pb - b) * p[3];
    }
    else if (op == 10)
    {
        float t = MrdOpClamp01(y);
        if (p[7] != 1.0f) t = MrdOpSignedPow(t, p[7]);
        float dr = p[0] + (p[3] - p[0]) * t;
        float dg = p[1] + (p[4] - p[1]) * t;
        float db = p[2] + (p[5] - p[2]) * t;
        r = r + (dr - r) * p[6];
        g = g + (dg - g) * p[6];
        b = b + (db - b) * p[6];
    }
    else if (op == 11)
    {
        float t = MrdOpClamp01(y);
        float dr;
        float dg;
        float db;
        if (t < p[9])
        {
            float u = t / p[9];
            dr = p[0] + (p[3] - p[0]) * u;
            dg = p[1] + (p[4] - p[1]) * u;
            db = p[2] + (p[5] - p[2]) * u;
        }
        else
        {
            float u = (t - p[9]) / (1.0f - p[9]);
            dr = p[3] + (p[6] - p[3]) * u;
            dg = p[4] + (p[7] - p[4]) * u;
            db = p[5] + (p[8] - p[5]) * u;
        }
        r = r + (dr - r) * p[10];
        g = g + (dg - g) * p[10];
        b = b + (db - b) * p[10];
    }
    else if (op == 12)
    {
        float t = MrdOpClamp01(y) * 3.0f;
        float seg = floor(t);
        seg = seg > 2.0f ? 2.0f : seg;
        float u = t - seg;
        int k = (int)seg * 3;
        float dr = p[k] + (p[k + 3] - p[k]) * u;
        float dg = p[k + 1] + (p[k + 4] - p[k + 1]) * u;
        float db = p[k + 2] + (p[k + 5] - p[k + 2]) * u;
        r = r + (dr - r) * p[12];
        g = g + (dg - g) * p[12];
        b = b + (db - b) * p[12];
    }
    else if (op == 13)
    {
        float v = p[0] * r + p[1] * g + p[2] * b;
        r = r + (v * p[3] - r) * p[6];
        g = g + (v * p[4] - g) * p[6];
        b = b + (v * p[5] - b) * p[6];
    }
    else if (op == 14)
    {
        float cb = (b - y) / kCb;
        float cr = (r - y) / kCr;
        float chroma = sqrt(cb * cb + cr * cr);
        if (y < p[0] || y > p[1] || chroma > p[2])
        {
            float on = 1.0f;
            if (p[6] > 0.0f)
            {
                float k = floor((lx + ly) / p[6]);
                on = (k * 0.5f != floor(k * 0.5f)) ? 0.0f : 1.0f;
            }
            r = p[3] * on;
            g = p[4] * on;
            b = p[5] * on;
        }
        else if (i0 == 2)
        {
            r = y;
            g = y;
            b = y;
        }
        else if (i0 == 3)
        {
            al = 0.0f;
        }
    }
    else if (op == 15)
    {
        float yc = MrdOpClamp01(y);
        float cr0 = MrdOpClamp01(r);
        float cg0 = MrdOpClamp01(g);
        float cb0 = MrdOpClamp01(b);
        float orr = cr0 < 0.5f ? 2.0f * cr0 * yc : 1.0f - 2.0f * (1.0f - cr0) * (1.0f - yc);
        float og = cg0 < 0.5f ? 2.0f * cg0 * yc : 1.0f - 2.0f * (1.0f - cg0) * (1.0f - yc);
        float ob = cb0 < 0.5f ? 2.0f * cb0 * yc : 1.0f - 2.0f * (1.0f - cb0) * (1.0f - yc);
        orr = (orr - 0.5f) * p[1] + 0.5f;
        og = (og - 0.5f) * p[1] + 0.5f;
        ob = (ob - 0.5f) * p[1] + 0.5f;
        r = r + (orr - r) * p[0];
        g = g + (og - g) * p[0];
        b = b + (ob - b) * p[0];
    }
    else if (op == 16)
    {
        float tb = g + ((r + g) * 0.5f - g) * p[1];
        b = b + (tb - b) * p[0];
    }
    else if (op == 17)
    {
        float s = p[1];
        float tr = r * (1.0f + s) - (g + b) * 0.5f * s;
        float tg = g * (1.0f + s) - (r + b) * 0.5f * s;
        float tb = b * (1.0f + s) - (r + g) * 0.5f * s;
        r = r + (tr - r) * p[0];
        g = g + (tg - g) * p[0];
        b = b + (tb - b) * p[0];
    }
    else if (op == 18)
    {
        float zr;
        float zg;
        float zb;
        if (i0 == 2)
        {
            zr = 0.5f - 0.5f * cos(kTwoPi * p[0] * r + p[1]);
            zg = 0.5f - 0.5f * cos(kTwoPi * p[0] * g + p[1]);
            zb = 0.5f - 0.5f * cos(kTwoPi * p[0] * b + p[1]);
        }
        else
        {
            zr = 0.5f - 0.5f * cos(kTwoPi * p[0] * y + p[1]);
            zg = zr;
            zb = zr;
        }
        r = r + (zr - r) * p[2];
        g = g + (zg - g) * p[2];
        b = b + (zb - b) * p[2];
    }
    else if (op == 19)
    {
        float fx = lx * invDsx;
        float fy = ly * invDsy;
        float s = 0.5f + 0.5f * cos(kTwoPi * fy / p[0]);
        float mask = 1.0f - p[1] * (1.0f - s);
        float br = r;
        float bg = g;
        float bb = b;
        if (i0)
        {
            br = y;
            bg = y;
            bb = y;
        }
        if (p[2] > 0.0f)
        {
            float n = (MrdHash01((unsigned int)(int)floor(fx), (unsigned int)(int)floor(fy), salt) -
                       0.5f) * p[2];
            br = br + n;
            bg = bg + n;
            bb = bb + n;
        }
        float wr = 1.0f;
        float wg = 1.0f;
        float wb = 1.0f;
        if (!i0 && p[3] > 0.0f)
        {
            float k = floor(fx * 3.0f / p[0]);
            float kk = k - 3.0f * floor(k / 3.0f);
            float hi = 1.0f + p[3];
            float lo = 1.0f - 0.5f * p[3];
            wr = kk == 0.0f ? hi : lo;
            wg = kk == 1.0f ? hi : lo;
            wb = kk == 2.0f ? hi : lo;
        }
        r = br * mask * wr;
        g = bg * mask * wg;
        b = bb * mask * wb;
    }
    else if (op == 20)
    {
        float dx = p[2] - p[0];
        float dy = p[3] - p[1];
        float len2 = dx * dx + dy * dy;
        float t = len2 > 1e-9f ? ((lx - p[0]) * dx + (ly - p[1]) * dy) / len2 : 0.0f;
        t = MrdOpClamp01(t);
        float gr = p[4] + (p[7] - p[4]) * t;
        float gg = p[5] + (p[8] - p[5]) * t;
        float gb = p[6] + (p[9] - p[6]) * t;
        if (p[10] > 0.0f)
        {
            float n = (MrdHash01((unsigned int)(int)floor(lx * invDsx),
                                 (unsigned int)(int)floor(ly * invDsy), salt) - 0.5f) * p[10];
            gr = gr + n;
            gg = gg + n;
            gb = gb + n;
        }
        float orr = gr;
        float og = gg;
        float ob = gb;
        float oa = al;
        int m = i0;
        if (m == 2)
        {
            orr = r * gr;
            og = g * gg;
            ob = b * gb;
        }
        else if (m == 3)
        {
            orr = 1.0f - (1.0f - r) * (1.0f - gr);
            og = 1.0f - (1.0f - g) * (1.0f - gg);
            ob = 1.0f - (1.0f - b) * (1.0f - gb);
        }
        else if (m == 4)
        {
            orr = r + gr;
            og = g + gg;
            ob = b + gb;
        }
        else if (m == 5)
        {
            orr = r < 0.5f ? 2.0f * r * gr : 1.0f - 2.0f * (1.0f - r) * (1.0f - gr);
            og = g < 0.5f ? 2.0f * g * gg : 1.0f - 2.0f * (1.0f - g) * (1.0f - gg);
            ob = b < 0.5f ? 2.0f * b * gb : 1.0f - 2.0f * (1.0f - b) * (1.0f - gb);
        }
        else if (i1)
        {
            oa = 1.0f;
        }
        r = r + (orr - r) * p[11];
        g = g + (og - g) * p[11];
        b = b + (ob - b) * p[11];
        al = al + (oa - al) * p[11];
    }
    else if (op == 21)
    {
        unsigned int ix = (unsigned int)(int)floor(lx);
        unsigned int iy = (unsigned int)(int)floor(ly);
        float m = (MrdHash01(ix, iy, salt) - 0.5f) * p[1];
        r = r + m + (MrdHash01(ix, iy, salt ^ 0x68E31DA4u) - 0.5f) * p[0];
        g = g + m + (MrdHash01(ix, iy, salt ^ 0x2C1B3C6Du) - 0.5f) * p[0];
        b = b + m + (MrdHash01(ix, iy, salt ^ 0x297A2D39u) - 0.5f) * p[0];
    }
    else if (op == 22)
    {
        float lr = MrdCsDecode(i0, r) * p[9];
        float lg = MrdCsDecode(i0, g) * p[9];
        float lb = MrdCsDecode(i0, b) * p[9];
        float orr = MrdCsEncode(i1, p[0] * lr + p[1] * lg + p[2] * lb);
        float og = MrdCsEncode(i1, p[3] * lr + p[4] * lg + p[5] * lb);
        float ob = MrdCsEncode(i1, p[6] * lr + p[7] * lg + p[8] * lb);
        if (i2 == 2)
        {
            orr = orr < 0.0f ? 0.0f : orr;
            og = og < 0.0f ? 0.0f : og;
            ob = ob < 0.0f ? 0.0f : ob;
        }
        else if (i2 == 3)
        {
            orr = MrdOpClamp01(orr);
            og = MrdOpClamp01(og);
            ob = MrdOpClamp01(ob);
        }
        r = r + (orr - r) * p[10];
        g = g + (og - g) * p[10];
        b = b + (ob - b) * p[10];
    }
    else if (op == 23)
    {
        float w = MrdOpSmooth(p[0], p[0] + p[1], y);
        float s = w;
        if (i0 == 2)
        {
            float top = 1.0f - p[0] > 1e-4f ? 1.0f - p[0] : 1e-4f;
            float ys = (y - p[0] > 0.0f ? y - p[0] : 0.0f) / top;
            s = y > 1e-6f ? w * ys / y : 0.0f;
        }
        s = s * p[2];
        r = r + (r * s - r) * p[3];
        g = g + (g * s - g) * p[3];
        b = b + (b * s - b) * p[3];
    }
    float4 o;
    o.x = b;
    o.y = g;
    o.z = r;
    o.w = al;
    return o;
}

/* Standard color-op value list (MUST match MrdColorOpValues). */
#define MRD_COLOROP_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inDstW))((int)(inDstH)) \
    ((int)(inOffX))((int)(inOffY))((float)(inLayerX0))((float)(inLayerY0)) \
    ((float)(inInvDsx))((float)(inInvDsy))((int)(inOp))((int)(inI0))((int)(inI1))((int)(inI2)) \
    ((int)(inI3))((int)(inSalt)) \
    ((float)(inP0))((float)(inP1))((float)(inP2))((float)(inP3))((float)(inP4))((float)(inP5)) \
    ((float)(inP6))((float)(inP7))((float)(inP8))((float)(inP9))((float)(inP10))((float)(inP11)) \
    ((float)(inP12))((float)(inP13))((float)(inP14))((float)(inP15))

#endif  /* MRD_COLOROPS_DEVICE_H */
