/* Shared GPU mirror of the separable per-channel blur engine (mrd/chanblur.h,
** core/src/chanblur.cpp). Statement-for-statement, same order; change both
** together. Include after mrd_warp_device.h. BGRA worlds: slot c0 lives in .z,
** c1 in .y, c2 in .x, c3 in .w (so a no-transform intermediate is a plain
** image). */
#ifndef MRD_CHANBLUR_DEVICE_H
#define MRD_CHANBLUR_DEVICE_H

GF_DEVICE_FUNCTION float MrdCbWeight(int k, float width, int filter)
{
    float ak = (float)(k < 0 ? -k : k);
    if (filter == 1)
    {
        float sigma = width * 0.5f > 1e-3f ? width * 0.5f : 1e-3f;
        float t = ak / sigma;
        return exp(-0.5f * t * t);
    }
    if (filter == 2)
    {
        float w = 1.0f - ak / (0.5f * width + 1.0f);
        return w > 0.0f ? w : 0.0f;
    }
    float w = 0.5f * width - ak + 1.0f;
    return w < 0.0f ? 0.0f : (w > 1.0f ? 1.0f : w);
}

GF_DEVICE_FUNCTION float4 MrdCbTap(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int ix,
                                   int iy, int edge, bool is16f)
{
    int tx = MrdWarpTap(ix, w, edge);
    int ty = MrdWarpTap(iy, h, edge);
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    if (tx < 0 || ty < 0) return z;
    return ReadFloat4(img, ty * pitch + tx, is16f);
}

/* Pre-transform a straight BGRA pixel into slots (c0 .z, c1 .y, c2 .x, c3 .w). */
GF_DEVICE_FUNCTION float4 MrdCbPre(float4 s, int pre)
{
    float4 o = s;
    if (pre == 1)
    {
        o.z = s.z * s.w;
        o.y = s.y * s.w;
        o.x = s.x * s.w;
    }
    else if (pre == 2)
    {
        float y = 0.2126f * s.z + 0.7152f * s.y + 0.0722f * s.x;
        o.z = y;
        o.y = (s.x - y) / 1.8556f;
        o.x = (s.z - y) / 1.5748f;
    }
    return o;
}

GF_DEVICE_FUNCTION float4 MrdChanBlurHPixel(GF_PTR_READ_ONLY(float4) src, int pitch, int w, int h,
                                            bool is16f, int sx, int sy, int rx, int filter,
                                            int edge, int pre, float w0, float w1, float w2,
                                            float w3)
{
    float s0 = 0.0f;
    float s1 = 0.0f;
    float s2 = 0.0f;
    float s3 = 0.0f;
    float a0 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float a3 = 0.0f;
    for (int k = -rx; k <= rx; ++k)
    {
        float4 v = MrdCbPre(MrdCbTap(src, pitch, w, h, sx + k, sy, edge, is16f), pre);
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
    float4 o;
    o.z = a0 > 0.0f ? s0 / a0 : 0.0f;
    o.y = a1 > 0.0f ? s1 / a1 : 0.0f;
    o.x = a2 > 0.0f ? s2 / a2 : 0.0f;
    o.w = a3 > 0.0f ? s3 / a3 : 0.0f;
    return o;
}

/* V pass: inter is always in range (apron). aux = the original source for
** the soft-focus combine (index ax, ay with the edge policy). */
GF_DEVICE_FUNCTION float4 MrdChanBlurVPixel(GF_PTR_READ_ONLY(float4) inter, int ipitch, int x,
                                            int iy, int ry, int filter, float w0, float w1,
                                            float w2, float w3, int post, int combine, float q0,
                                            float q1, float q2, float q3, float q4,
                                            GF_PTR_READ_ONLY(float4) aux, int apitch, int aw,
                                            int ah, int ax, int ay, int edge, bool is16f)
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
        float4 v = ReadFloat4(inter, (iy + k) * ipitch + x, is16f);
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
    float c0 = a0 > 0.0f ? s0 / a0 : 0.0f;
    float c1 = a1 > 0.0f ? s1 / a1 : 0.0f;
    float c2 = a2 > 0.0f ? s2 / a2 : 0.0f;
    float c3 = a3 > 0.0f ? s3 / a3 : 0.0f;
    if (post == 1)
    {
        float inv = c3 > 1e-9f ? 1.0f / c3 : 0.0f;
        c0 = c0 * inv;
        c1 = c1 * inv;
        c2 = c2 * inv;
    }
    else if (post == 2)
    {
        float yy = c0 * q0;
        float cb = c1 * q1;
        float cr = c2 * q1;
        float r = yy + 1.5748f * cr;
        float b = yy + 1.8556f * cb;
        float g = (yy - 0.2126f * r - 0.0722f * b) / 0.7152f;
        c0 = r;
        c1 = g;
        c2 = b;
    }
    if (combine == 1)
    {
        float4 o = MrdCbTap(aux, apitch, aw, ah, ax, ay, edge, is16f);
        float lum = 0.2126f * c0 + 0.7152f * c1 + 0.0722f * c2;
        float hk = lum - q3 > 0.0f ? (lum - q3) * q4 : 0.0f;
        c0 = o.z + (c0 - o.z) * q2 + c0 * hk;
        c1 = o.y + (c1 - o.y) * q2 + c1 * hk;
        c2 = o.x + (c2 - o.x) * q2 + c2 * hk;
        c3 = o.w + (c3 - o.w) * q2;
    }
    float4 r4;
    r4.z = c0;
    r4.y = c1;
    r4.x = c2;
    r4.w = c3;
    return r4;
}

/* Shared values for both passes — MUST match mrd::MrdChanBlurValues. */
#define MRD_CHANBLUR_VALUES \
    ((int)(inSrcPitch))((int)(inAuxPitch))((int)(inDstPitch))((int)(in16f)) \
    ((int)(inSrcW))((int)(inSrcH))((int)(inAuxW))((int)(inAuxH))((int)(inDstW))((int)(inDstH)) \
    ((int)(inOffX))((int)(inOffY))((int)(inAuxOffX))((int)(inAuxOffY)) \
    ((int)(inRadius))((int)(inFilter))((int)(inEdge))((int)(inPre))((int)(inPost)) \
    ((int)(inCombine))((float)(inW0))((float)(inW1))((float)(inW2))((float)(inW3)) \
    ((float)(inQ0))((float)(inQ1))((float)(inQ2))((float)(inQ3))((float)(inQ4))

#endif  /* MRD_CHANBLUR_DEVICE_H */
