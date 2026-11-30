/* Shared GPU mirror of the glow-family engine (mrd/glowfx.h,
** core/src/glowfx.cpp). Statement-for-statement, same order; change both
** together. Include after mrd_noise_device.h, mrd_warp_device.h and
** mrd_chanblur_device.h (the H pass is MrdChanBlurHPixel with pre 0).
** BGRA worlds: slot c0 in .z, c1 .y, c2 .x, c3 .w. */
#ifndef MRD_GLOWFX_DEVICE_H
#define MRD_GLOWFX_DEVICE_H

GF_DEVICE_FUNCTION float4 MrdGxTap(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int ix,
                                   int iy, bool is16f)
{
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    if (ix < 0 || iy < 0 || ix >= w || iy >= h) return z;
    return ReadFloat4(img, iy * pitch + ix, is16f);
}

GF_DEVICE_FUNCTION float MrdGxLuma(float4 c) { return 0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x; }

GF_DEVICE_FUNCTION float MrdGlowKnee(float c, float thr, float soft)
{
    if (soft <= 0.0f) return c > thr ? c - thr : 0.0f;
    float lo = thr - soft;
    if (c <= lo) return 0.0f;
    if (c >= thr + soft) return c - thr;
    float d = c - lo;
    return d * d / (4.0f * soft);
}

GF_DEVICE_FUNCTION float MrdGlowSmooth(float e0, float e1, float x)
{
    if (e1 <= e0) return x < e0 ? 0.0f : 1.0f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

/* Extract at dst-relative (x, y); src index (x + offX, y + offY). */
GF_DEVICE_FUNCTION float4 MrdGlowExtractPixel(GF_PTR_READ_ONLY(float4) src, int pitch, int w,
                                              int h, bool is16f, int x, int y, int offX, int offY,
                                              int extract, float e0, float e1, float e2, float e3,
                                              float e4, float e5, float e6)
{
    int sx = x + offX;
    int sy = y + offY;
    float4 s = MrdGxTap(src, pitch, w, h, sx, sy, is16f);
    float4 o;
    if (extract == 2)
    {
        float L = MrdGxLuma(s);
        float d = e0 > 0.0f ? (e0 - L > 0.0f ? (e0 - L) / e0 : 0.0f) * s.w : 0.0f;
        o.x = d; o.y = d; o.z = d; o.w = d;
        return o;
    }
    if (extract == 3)
    {
        float l[9];
        for (int j = 0; j < 3; ++j)
        {
            for (int i = 0; i < 3; ++i)
            {
                float4 t = MrdGxTap(src, pitch, w, h, sx + i - 1, sy + j - 1, is16f);
                l[j * 3 + i] = MrdGxLuma(t) * t.w;
            }
        }
        float gx = (l[2] + 2.0f * l[5] + l[8]) - (l[0] + 2.0f * l[3] + l[6]);
        float gy = (l[6] + 2.0f * l[7] + l[8]) - (l[0] + 2.0f * l[1] + l[2]);
        float mag = sqrt(gx * gx + gy * gy) * 0.25f;
        float m = (mag - e0 > 0.0f ? mag - e0 : 0.0f) * e2;
        m = m > 1.0f ? 1.0f : m;
        o.z = e3 * m; o.y = e4 * m; o.x = e5 * m; o.w = m;
        return o;
    }
    if (extract == 4)
    {
        float m = MrdGlowSmooth(e0 - e1, e0 + e1, MrdGxLuma(s)) * s.w;
        float cr = e6 > 0.5f ? s.z : e3;
        float cg = e6 > 0.5f ? s.y : e4;
        float cb = e6 > 0.5f ? s.x : e5;
        o.z = cr * m; o.y = cg * m; o.x = cb * m; o.w = m;
        return o;
    }
    float hr = MrdGlowKnee(s.z, e0, e1) * e2 * e3 * s.w;
    float hg = MrdGlowKnee(s.y, e0, e1) * e2 * e4 * s.w;
    float hb = MrdGlowKnee(s.x, e0, e1) * e2 * e5 * s.w;
    float cov = hr > hg ? hr : hg;
    cov = cov > hb ? cov : hb;
    cov = cov > 1.0f ? 1.0f : cov;
    o.z = hr; o.y = hg; o.x = hb; o.w = cov;
    return o;
}

/* V blur of the H result t (row iy + k, always in range), accumulated into
** acc: out = (first ? 0 : acc) + g * blur. */
GF_DEVICE_FUNCTION float4 MrdGlowVPixel(GF_PTR_READ_ONLY(float4) t, int tpitch,
                                        GF_PTR_READ_ONLY(float4) acc, int apitch, int x, int y,
                                        int iy, int ry, int filter, float w0, float w1, float w2,
                                        float w3, float g, int first, bool is16f)
{
    float s0 = 0.0f;
    float s1 = 0.0f;
    float s2 = 0.0f;
    float s3 = 0.0f;
    float a0 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float a3 = 0.0f;
    for (int k = -ry; k <= ry; ++k)
    {
        float4 v = ReadFloat4(t, (iy + k) * tpitch + x, is16f);
        float k0 = MrdCbWeight(k, w0, filter);
        float k1 = MrdCbWeight(k, w1, filter);
        float k2 = MrdCbWeight(k, w2, filter);
        float k3 = MrdCbWeight(k, w3, filter);
        s0 += k0 * v.z;
        s1 += k1 * v.y;
        s2 += k2 * v.x;
        s3 += k3 * v.w;
        a0 += k0;
        a1 += k1;
        a2 += k2;
        a3 += k3;
    }
    float4 prev;
    prev.x = 0.0f; prev.y = 0.0f; prev.z = 0.0f; prev.w = 0.0f;
    if (!first) prev = ReadFloat4(acc, y * apitch + x, is16f);
    float4 o;
    o.z = prev.z + g * (a0 > 0.0f ? s0 / a0 : 0.0f);
    o.y = prev.y + g * (a1 > 0.0f ? s1 / a1 : 0.0f);
    o.x = prev.x + g * (a2 > 0.0f ? s2 / a2 : 0.0f);
    o.w = prev.w + g * (a3 > 0.0f ? s3 / a3 : 0.0f);
    return o;
}

GF_DEVICE_FUNCTION float4 MrdGlowCompositePixel(GF_PTR_READ_ONLY(float4) src, int pitch, int w,
                                                int h, bool is16f, int sx, int sy, float4 G,
                                                int comp, float c0, float c1, float c2, float c3,
                                                float c4, float c5, float c6, float c7, float c8,
                                                float c9, float c11, float fx, float fy,
                                                unsigned int salt)
{
    float kTwoPi = 6.28318530717958647692f;
    if (comp == 8)
    {
        float4 S0 = MrdGxTap(src, pitch, w, h, sx, sy, is16f);
        float4 ob;
        if (c2 > 0.5f)
        {
            float l = c1 + c0 * MrdGxLuma(G);
            ob.z = l;
            ob.y = l;
            ob.x = l;
            ob.w = S0.w;
            return ob;
        }
        ob.z = c1 + c0 * G.z;
        ob.y = c1 + c0 * G.y;
        ob.x = c1 + c0 * G.x;
        ob.w = S0.w;
        return ob;
    }
    G.z = G.z > 0.0f ? G.z : 0.0f;
    G.y = G.y > 0.0f ? G.y : 0.0f;
    G.x = G.x > 0.0f ? G.x : 0.0f;
    G.w = G.w > 0.0f ? G.w : 0.0f;
    float4 S = MrdGxTap(src, pitch, w, h, sx, sy, is16f);
    float mloc = MrdGlowSmooth(c1 - c2, c1 + c2, MrdGxLuma(S)) * S.w;
    float4 o;
    if (comp == 3)
    {
        float k = G.z * c0;
        k = k > 1.0f ? 1.0f : k;
        float oa = S.w + k * (1.0f - S.w);
        float inv = 1.0f / (oa > 1e-6f ? oa : 1e-6f);
        float f = S.w * (1.0f - k) * inv;
        o.z = S.z * f; o.y = S.y * f; o.x = S.x * f; o.w = oa;
        return o;
    }
    if (comp == 4)
    {
        float k = MrdGxLuma(G) * c0;
        k = (k > 1.0f ? 1.0f : k) * (1.0f - mloc);
        o.z = S.z * (1.0f - k); o.y = S.y * (1.0f - k); o.x = S.x * (1.0f - k); o.w = S.w;
        return o;
    }
    if (c9 > 0.5f)
    {
        S.x = 0.0f; S.y = 0.0f; S.z = 0.0f; S.w = 0.0f;
    }
    float gr;
    float gg;
    float gb;
    float ga;
    if (comp == 5 || comp == 6)
    {
        float v = G.w > 1.0f ? 1.0f : G.w;
        float amt;
        float ph;
        if (comp == 5)
        {
            amt = v * c0 * (1.0f - mloc);
            ph = v * c3 + c4;
        }
        else
        {
            float t = v * c3 + c4;
            float wv = 0.5f + 0.5f * cos(kTwoPi * t);
            amt = pow(wv, c5) * c0 * MrdGlowSmooth(0.0f, 0.05f, v);
            ph = v * c7 + c4;
        }
        gr = (0.5f + 0.5f * cos(kTwoPi * ph)) * amt;
        gg = (0.5f + 0.5f * cos(kTwoPi * (ph + 0.33333333f))) * amt;
        gb = (0.5f + 0.5f * cos(kTwoPi * (ph + 0.66666667f))) * amt;
        ga = amt > 1.0f ? 1.0f : amt;
    }
    else
    {
        float k = comp == 7 ? c0 * (1.0f - mloc) : c0;
        gr = G.z * k;
        gg = G.y * k;
        gb = G.x * k;
        ga = G.w * k;
        ga = ga > 1.0f ? 1.0f : ga;
    }
    if (c8 > 0.0f)
    {
        float n1 = MrdValueNoise01(fx + c11, fy, c6, salt);
        float n2 = MrdValueNoise01(fx, fy - c11, c6 * 0.7f, salt ^ 0x68E31DA4u);
        float n = (n1 + n2 - 1.0f) * c8 + 0.5f;
        n = n < 0.0f ? 0.0f : (n > 1.0f ? 1.0f : n);
        gr = gr * n;
        gg = gg * n;
        gb = gb * n;
        ga = ga * n;
    }
    float oa = S.w + ga * (1.0f - S.w);
    float inv = 1.0f / (oa > 1e-6f ? oa : 1e-6f);
    if (comp == 2)
    {
        float sr = S.z * S.w;
        float sg = S.y * S.w;
        float sb = S.x * S.w;
        float cr = sr > 1.0f ? 1.0f : sr;
        float cg = sg > 1.0f ? 1.0f : sg;
        float cb = sb > 1.0f ? 1.0f : sb;
        float qr = gr > 1.0f ? 1.0f : gr;
        float qg = gg > 1.0f ? 1.0f : gg;
        float qb = gb > 1.0f ? 1.0f : gb;
        o.z = (cr + qr - cr * qr) * inv;
        o.y = (cg + qg - cg * qg) * inv;
        o.x = (cb + qb - cb * qb) * inv;
        o.w = oa;
        return o;
    }
    o.z = (S.z * S.w + gr) * inv;
    o.y = (S.y * S.w + gg) * inv;
    o.x = (S.x * S.w + gb) * inv;
    o.w = oa;
    return o;
}

/* Pyramid down: block (u, v) of layer-aligned f x f blocks = box average of E
** (E(0,0) at layer (ex0, ey0); outside E adds 0). Mirrors GlowFxRender. */
GF_DEVICE_FUNCTION float4 MrdGlowDownPixel(GF_PTR_READ_ONLY(float4) e, int epitch, int ew, int eh,
                                           int u, int v, int f, int bx0, int by0, int ex0,
                                           int ey0, bool is16f)
{
    float q0 = 0.0f;
    float q1 = 0.0f;
    float q2 = 0.0f;
    float q3 = 0.0f;
    for (int j = 0; j < f; ++j)
    {
        int ey = (by0 + v) * f + j - ey0;
        for (int i = 0; i < f; ++i)
        {
            int ex = (bx0 + u) * f + i - ex0;
            if (ex < 0 || ey < 0 || ex >= ew || ey >= eh) continue;
            float4 t = ReadFloat4(e, ey * epitch + ex, is16f);
            q0 += t.z;
            q1 += t.y;
            q2 += t.x;
            q3 += t.w;
        }
    }
    float inv = 1.0f / (float)(f * f);
    float4 o;
    o.z = q0 * inv;
    o.y = q1 * inv;
    o.x = q2 * inv;
    o.w = q3 * inv;
    return o;
}

/* Pyramid up: bilinear from the blurred blocks at the dst pixel's layer
** position, accumulated: (first ? 0 : acc) + g * sample. */
GF_DEVICE_FUNCTION float4 MrdGlowUpPixel(GF_PTR_READ_ONLY(float4) bl, int bpitch, int bw, int bh,
                                         GF_PTR_READ_ONLY(float4) acc, int apitch, int x, int y,
                                         float layerX0, float layerY0, int f, int bx0, int by0,
                                         float g, int first, bool is16f)
{
    float fx = (layerX0 + (float)x + 0.5f) / (float)f - 0.5f - (float)bx0;
    float fy = (layerY0 + (float)y + 0.5f) / (float)f - 0.5f - (float)by0;
    float x0f = floor(fx);
    float y0f = floor(fy);
    float tx = fx - x0f;
    float ty = fy - y0f;
    int u0 = (int)x0f;
    int v0 = (int)y0f;
    int u1 = u0 + 1;
    int v1 = v0 + 1;
    u0 = u0 < 0 ? 0 : (u0 > bw - 1 ? bw - 1 : u0);
    u1 = u1 < 0 ? 0 : (u1 > bw - 1 ? bw - 1 : u1);
    v0 = v0 < 0 ? 0 : (v0 > bh - 1 ? bh - 1 : v0);
    v1 = v1 < 0 ? 0 : (v1 > bh - 1 ? bh - 1 : v1);
    float4 b00 = ReadFloat4(bl, v0 * bpitch + u0, is16f);
    float4 b10 = ReadFloat4(bl, v0 * bpitch + u1, is16f);
    float4 b01 = ReadFloat4(bl, v1 * bpitch + u0, is16f);
    float4 b11 = ReadFloat4(bl, v1 * bpitch + u1, is16f);
    float c00 = (1.0f - tx) * (1.0f - ty);
    float c10 = tx * (1.0f - ty);
    float c01 = (1.0f - tx) * ty;
    float c11 = tx * ty;
    float4 prev;
    prev.x = 0.0f; prev.y = 0.0f; prev.z = 0.0f; prev.w = 0.0f;
    if (!first) prev = ReadFloat4(acc, y * apitch + x, is16f);
    float4 o;
    o.z = prev.z + g * (b00.z * c00 + b10.z * c10 + b01.z * c01 + b11.z * c11);
    o.y = prev.y + g * (b00.y * c00 + b10.y * c10 + b01.y * c01 + b11.y * c11);
    o.x = prev.x + g * (b00.x * c00 + b10.x * c10 + b01.x * c01 + b11.x * c11);
    o.w = prev.w + g * (b00.w * c00 + b10.w * c10 + b01.w * c01 + b11.w * c11);
    return o;
}

/* Depth slices (Z glow): t in [0, 1] of the depth world at (ix, iy) — mirrors
** mrd::GlowDepthT (premultiplied luma; invert; [znear, zfar] -> [0, 1]). */
GF_DEVICE_FUNCTION float MrdGlowDepthT(GF_PTR_READ_ONLY(float4) z, int pitch, int w, int h, bool is16f,
                                       int ix, int iy, int invert, float znear, float zfar)
{
    float4 p = MrdGxTap(z, pitch, w, h, ix, iy, is16f);
    float d = MrdGxLuma(p) * p.w;
    d = d < 0.0f ? 0.0f : (d > 1.0f ? 1.0f : d);
    if (invert != 0) d = 1.0f - d;
    float span = zfar - znear;
    float sp = span >= 0.0f ? (span > 1e-4f ? span : 1e-4f) : (span < -1e-4f ? span : -1e-4f);
    float t = (d - znear) / sp;
    return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
}

/* Slice `slice` of E at E pixel (x, y): E x max(0, 1 - |t (layers - 1) - slice|)
** with t read at depth (x + offX, y + offY) (offX/offY include the apron). */
GF_DEVICE_FUNCTION float4 MrdGlowZSlicePixel(GF_PTR_READ_ONLY(float4) e, int epitch,
                                             GF_PTR_READ_ONLY(float4) z, int zpitch, int zw, int zh,
                                             bool is16f, int x, int y, int offX, int offY, int invert,
                                             float znear, float zfar, int layers, int slice)
{
    float t = MrdGlowDepthT(z, zpitch, zw, zh, is16f, x + offX, y + offY, invert, znear, zfar);
    float hh = 1.0f - fabs(t * (float)(layers - 1) - (float)slice);
    hh = hh > 0.0f ? hh : 0.0f;
    float4 c = ReadFloat4(e, y * epitch + x, is16f);
    float4 o;
    o.z = c.z * hh;
    o.y = c.y * hh;
    o.x = c.x * hh;
    o.w = c.w * hh;
    return o;
}

/* Depth-slice values — MUST match mrd::MrdGlowZValues. */
#define MRD_GLOWZ_VALUES \
    ((int)(inEPitch))((int)(inZPitch))((int)(inDstPitch))((int)(in16f))((int)(inZW))((int)(inZH)) \
    ((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inInvert))((int)(inLayers)) \
    ((int)(inSlice))((float)(inZnear))((float)(inZfar))

/* Edge flash (mrd::GlowFxArgs::flash): the Back's extract at E pixel (x, y)
** (dst-relative x - rx) where the Front does not cover it. */
GF_DEVICE_FUNCTION float4 MrdGlowFlashBackPixel(GF_PTR_READ_ONLY(float4) back, int bpitch, int bw, int bh,
                                                GF_PTR_READ_ONLY(float4) front, int fpitch, int fw, int fh,
                                                bool is16f, int x, int y, int offX, int offY, int offBX, int offBY,
                                                int hasBack, int extract, float e0, float e1, float e2, float e3,
                                                float e4, float e5, float e6)
{
    float4 e;
    e.x = 0.0f; e.y = 0.0f; e.z = 0.0f; e.w = 0.0f;
    if (hasBack == 0) return e;
    e = MrdGlowExtractPixel(back, bpitch, bw, bh, is16f, x, y, offBX, offBY, extract, e0, e1, e2, e3, e4, e5, e6);
    float k = 1.0f - MrdGxTap(front, fpitch, fw, fh, x + offX, y + offY, is16f).w;
    e.z = e.z * k;
    e.y = e.y * k;
    e.x = e.x * k;
    e.w = e.w * k;
    return e;
}

/* G = (1 - aF) G0 + aF G1 at dst (x, y). */
GF_DEVICE_FUNCTION float4 MrdGlowFlashMixPixel(GF_PTR_READ_ONLY(float4) front, int fpitch, int fw, int fh,
                                               GF_PTR_READ_ONLY(float4) acc, GF_PTR_READ_ONLY(float4) acc2,
                                               int apitch, bool is16f, int x, int y, int offX, int offY)
{
    float k = MrdGxTap(front, fpitch, fw, fh, x + offX, y + offY, is16f).w;
    float4 g0 = ReadFloat4(acc, y * apitch + x, is16f);
    float4 g1 = ReadFloat4(acc2, y * apitch + x, is16f);
    float4 o;
    o.z = (1.0f - k) * g0.z + k * g1.z;
    o.y = (1.0f - k) * g0.y + k * g1.y;
    o.x = (1.0f - k) * g0.x + k * g1.x;
    o.w = (1.0f - k) * g0.w + k * g1.w;
    return o;
}

/* S = Front over Back (straight) at dst (x, y). */
GF_DEVICE_FUNCTION float4 MrdGlowFlashBasePixel(GF_PTR_READ_ONLY(float4) front, int fpitch, int fw, int fh,
                                                GF_PTR_READ_ONLY(float4) back, int bpitch, int bw, int bh,
                                                bool is16f, int x, int y, int offX, int offY, int offBX, int offBY,
                                                int hasBack)
{
    float4 f = MrdGxTap(front, fpitch, fw, fh, x + offX, y + offY, is16f);
    float4 b;
    b.x = 0.0f; b.y = 0.0f; b.z = 0.0f; b.w = 0.0f;
    if (hasBack != 0) b = MrdGxTap(back, bpitch, bw, bh, x + offBX, y + offBY, is16f);
    float oa = f.w + b.w * (1.0f - f.w);
    float inv = oa > 1e-6f ? 1.0f / oa : 0.0f;
    float4 o;
    o.z = (f.z * f.w + b.z * b.w * (1.0f - f.w)) * inv;
    o.y = (f.y * f.w + b.y * b.w * (1.0f - f.w)) * inv;
    o.x = (f.x * f.w + b.x * b.w * (1.0f - f.w)) * inv;
    o.w = oa;
    return o;
}

/* Edge-flash values — MUST match mrd::MrdGlowFlValues. */
#define MRD_GLOWFL_VALUES \
    ((int)(inSrcPitch))((int)(inBackPitch))((int)(inAccPitch))((int)(inEPitch))((int)(inSPitch))((int)(in16f)) \
    ((int)(inSrcW))((int)(inSrcH))((int)(inBackW))((int)(inBackH))((int)(inEw))((int)(inEh))((int)(inDstW)) \
    ((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inOffBX))((int)(inOffBY))((int)(inRx))((int)(inRy)) \
    ((int)(inHasBack))((int)(inExtract))((float)(inE0))((float)(inE1))((float)(inE2))((float)(inE3)) \
    ((float)(inE4))((float)(inE5))((float)(inE6))

/* Pyramid down / up values — MUST match mrd::MrdGlowPyrValues. */
#define MRD_GLOWP_VALUES \
    ((int)(inSrcPitch))((int)(inAuxPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW)) \
    ((int)(inSrcH))((int)(inDstW))((int)(inDstH))((int)(inF))((int)(inBx0))((int)(inBy0)) \
    ((int)(inEx0))((int)(inEy0))((float)(inLayerX0))((float)(inLayerY0))((float)(inG)) \
    ((int)(inFirst))

/* Extract pass values — MUST match mrd::MrdGlowXValues. */
#define MRD_GLOWX_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW))((int)(inSrcH)) \
    ((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inRx))((int)(inRy)) \
    ((int)(inExtract))((float)(inE0))((float)(inE1))((float)(inE2))((float)(inE3)) \
    ((float)(inE4))((float)(inE5))((float)(inE6))

/* V-accumulate pass values — MUST match mrd::MrdGlowVValues. */
#define MRD_GLOWV_VALUES \
    ((int)(inTPitch))((int)(inAccPitch))((int)(inDstPitch))((int)(in16f))((int)(inDstW)) \
    ((int)(inDstH))((int)(inRy))((int)(inRadius))((int)(inFilter))((float)(inW0))((float)(inW1)) \
    ((float)(inW2))((float)(inW3))((float)(inG))((int)(inFirst))

/* Composite pass values — MUST match mrd::MrdGlowCValues. */
#define MRD_GLOWC_VALUES \
    ((int)(inSrcPitch))((int)(inAccPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW)) \
    ((int)(inSrcH))((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY)) \
    ((int)(inComposite))((float)(inC0))((float)(inC1))((float)(inC2))((float)(inC3)) \
    ((float)(inC4))((float)(inC5))((float)(inC6))((float)(inC7))((float)(inC8))((float)(inC9)) \
    ((float)(inC11))((float)(inLayerX0))((float)(inLayerY0))((float)(inInvDsx)) \
    ((float)(inInvDsy))((int)(inSalt))

#endif  /* MRD_GLOWFX_DEVICE_H */
