/* Shared GPU mirror of the look engine (mrd/looks.h, core/src/looks.cpp):
** MrdLookApply (one built-in look, table in mrd_looks_table.h) and
** MrdLookPixel (host space -> LUT space, up to three looks, back, Amount).
** Same statements, same order as the CPU; change both together. Colors are
** carried r, g, b in .x .y .z here — BGRA only at MrdLookPixel's edges. */
#ifndef MRD_LOOKS_DEVICE_H
#define MRD_LOOKS_DEVICE_H

#include "mrd_colorspace_device.h"
#include "mrd_looks_table.h"

GF_CONSTANT(float) kMrdLookTable[MRD_LOOK_COUNT * MRD_LOOK_PARAMS] = {MRD_LOOK_TABLE};

GF_DEVICE_FUNCTION float MrdLkClamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

GF_DEVICE_FUNCTION float MrdLkSmooth(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

GF_DEVICE_FUNCTION float MrdLkSoft(float b, float s)
{
    if (s <= 0.5f) return b - (1.0f - 2.0f * s) * b * (1.0f - b);
    float d = b <= 0.25f ? ((16.0f * b - 12.0f) * b + 4.0f) * b : sqrt(b);
    return b + (2.0f * s - 1.0f) * (d - b);
}

GF_DEVICE_FUNCTION float MrdLkS(float x, float c) { return x + c * (x * x * (3.0f - 2.0f * x) - x); }

/* rgb in .x .y .z -> the look's rgb in .x .y .z. */
GF_DEVICE_FUNCTION float4 MrdLookApply(int look, float4 c)
{
    if (look < 1 || look > MRD_LOOK_COUNT) return c;
    int o = (look - 1) * MRD_LOOK_PARAMS;
    float r = c.x;
    float g = c.y;
    float b = c.z;
    float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    r = y * kMrdLookTable[o + 0] + r * (1.0f - kMrdLookTable[o + 0]);
    g = y * kMrdLookTable[o + 0] + g * (1.0f - kMrdLookTable[o + 0]);
    b = y * kMrdLookTable[o + 0] + b * (1.0f - kMrdLookTable[o + 0]);
    r = y + (r - y) * kMrdLookTable[o + 1];
    g = y + (g - y) * kMrdLookTable[o + 1];
    b = y + (b - y) * kMrdLookTable[o + 1];
    if (kMrdLookTable[o + 16] > 0.0f)
    {
        float t = MrdLkSmooth(kMrdLookTable[o + 17] - 0.35f, kMrdLookTable[o + 17] + 0.35f, y);
        float tr = kMrdLookTable[o + 10] + (kMrdLookTable[o + 13] - kMrdLookTable[o + 10]) * t;
        float tg = kMrdLookTable[o + 11] + (kMrdLookTable[o + 14] - kMrdLookTable[o + 11]) * t;
        float tb = kMrdLookTable[o + 12] + (kMrdLookTable[o + 15] - kMrdLookTable[o + 12]) * t;
        r = r + (MrdLkSoft(MrdLkClamp01(r), tr) - r) * kMrdLookTable[o + 16];
        g = g + (MrdLkSoft(MrdLkClamp01(g), tg) - g) * kMrdLookTable[o + 16];
        b = b + (MrdLkSoft(MrdLkClamp01(b), tb) - b) * kMrdLookTable[o + 16];
    }
    r = kMrdLookTable[o + 5] + r * (kMrdLookTable[o + 2] - kMrdLookTable[o + 5]);
    g = kMrdLookTable[o + 6] + g * (kMrdLookTable[o + 3] - kMrdLookTable[o + 6]);
    b = kMrdLookTable[o + 7] + b * (kMrdLookTable[o + 4] - kMrdLookTable[o + 7]);
    float ig = 1.0f / kMrdLookTable[o + 8];
    r = pow(r > 0.0f ? r : 0.0f, ig);
    g = pow(g > 0.0f ? g : 0.0f, ig);
    b = pow(b > 0.0f ? b : 0.0f, ig);
    float4 out;
    out.x = MrdLkS(MrdLkClamp01(r), kMrdLookTable[o + 9]);
    out.y = MrdLkS(MrdLkClamp01(g), kMrdLookTable[o + 9]);
    out.z = MrdLkS(MrdLkClamp01(b), kMrdLookTable[o + 9]);
    out.w = c.w;
    return out;
}

/* One slot: the look on the clamped color, mixed into v. */
GF_DEVICE_FUNCTION float4 MrdLookSlot(float4 v, int look, float mix)
{
    if (look == 0) return v;
    float4 w;
    w.x = MrdLkClamp01(v.x);
    w.y = MrdLkClamp01(v.y);
    w.z = MrdLkClamp01(v.z);
    w.w = v.w;
    w = MrdLookApply(look, w);
    v.x = v.x + (w.x - v.x) * mix;
    v.y = v.y + (w.y - v.y) * mix;
    v.z = v.z + (w.z - v.z) * mix;
    return v;
}

/* Mirrors mrd::LookPixel on a BGRA pixel; m0..m8 host -> LUT gamut,
** n0..n8 LUT -> host. */
GF_DEVICE_FUNCTION float4 MrdLookPixel(float4 px, int hostTf, int lutTf, int convert, int l0, int l1, int l2,
                                       float mix0, float mix1, float mix2, float amount, float m0, float m1,
                                       float m2, float m3, float m4, float m5, float m6, float m7, float m8,
                                       float n0, float n1, float n2, float n3, float n4, float n5, float n6,
                                       float n7, float n8)
{
    float4 v;
    v.x = px.z;
    v.y = px.y;
    v.z = px.x;
    v.w = px.w;
    if (convert != 0)
    {
        float lr = MrdCsDecode(hostTf, px.z);
        float lg = MrdCsDecode(hostTf, px.y);
        float lb = MrdCsDecode(hostTf, px.x);
        v.x = MrdCsEncode(lutTf, m0 * lr + m1 * lg + m2 * lb);
        v.y = MrdCsEncode(lutTf, m3 * lr + m4 * lg + m5 * lb);
        v.z = MrdCsEncode(lutTf, m6 * lr + m7 * lg + m8 * lb);
    }
    v = MrdLookSlot(v, l0, mix0);
    v = MrdLookSlot(v, l1, mix1);
    v = MrdLookSlot(v, l2, mix2);
    if (convert != 0)
    {
        float lr = MrdCsDecode(lutTf, v.x);
        float lg = MrdCsDecode(lutTf, v.y);
        float lb = MrdCsDecode(lutTf, v.z);
        v.x = MrdCsEncode(hostTf, n0 * lr + n1 * lg + n2 * lb);
        v.y = MrdCsEncode(hostTf, n3 * lr + n4 * lg + n5 * lb);
        v.z = MrdCsEncode(hostTf, n6 * lr + n7 * lg + n8 * lb);
    }
    float4 o;
    o.z = px.z + (v.x - px.z) * amount;
    o.y = px.y + (v.y - px.y) * amount;
    o.x = px.x + (v.z - px.x) * amount;
    o.w = px.w;
    return o;
}

/* MUST match mrd::MrdLookValues. */
#define MRD_LOOK_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inDstW))((int)(inDstH))((int)(inOffX)) \
    ((int)(inOffY))((int)(inActive))((int)(inHostTf))((int)(inLutTf))((int)(inConvert))((int)(inLook0)) \
    ((int)(inLook1))((int)(inLook2))((float)(inMix0))((float)(inMix1))((float)(inMix2))((float)(inAmount)) \
    ((float)(inM0))((float)(inM1))((float)(inM2))((float)(inM3))((float)(inM4))((float)(inM5))((float)(inM6)) \
    ((float)(inM7))((float)(inM8))((float)(inN0))((float)(inN1))((float)(inN2))((float)(inN3))((float)(inN4)) \
    ((float)(inN5))((float)(inN6))((float)(inN7))((float)(inN8))

#endif  /* MRD_LOOKS_DEVICE_H */
