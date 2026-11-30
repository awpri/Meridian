/* Shared GPU mirror of the two-layer blend engine (mrd/blend.h,
** core/src/blend.cpp). Statement-for-statement, same order; change both
** together. RGB triples travel as float4 (.z r .y g .x b; .w unused).
** BGRA: .x b .y g .z r .w a. */
#ifndef MRD_BLEND_DEVICE_H
#define MRD_BLEND_DEVICE_H

GF_DEVICE_FUNCTION float MrdBlMin(float a, float b) { return a < b ? a : b; }
GF_DEVICE_FUNCTION float MrdBlMax(float a, float b) { return a > b ? a : b; }

GF_DEVICE_FUNCTION float MrdBlDodge(float cb, float cs)
{
    if (cb <= 0.0f) return 0.0f;
    if (cs >= 1.0f) return 1.0f;
    return MrdBlMin(1.0f, cb / (1.0f - cs));
}

GF_DEVICE_FUNCTION float MrdBlBurn(float cb, float cs)
{
    if (cb >= 1.0f) return 1.0f;
    if (cs <= 0.0f) return 0.0f;
    return 1.0f - MrdBlMin(1.0f, (1.0f - cb) / cs);
}

GF_DEVICE_FUNCTION float MrdBlChannel(int m, float cb, float cs)
{
    if (m == 2) return cb + cs;
    if (m == 3) return MrdBlMax(cb - cs, 0.0f);
    if (m == 4) return cb * cs;
    if (m == 5) return cb + cs - cb * cs;
    if (m == 6) return cb <= 0.5f ? 2.0f * cb * cs : 1.0f - 2.0f * (1.0f - cb) * (1.0f - cs);
    if (m == 7)
    {
        if (cs <= 0.5f) return cb - (1.0f - 2.0f * cs) * cb * (1.0f - cb);
        float d = cb <= 0.25f ? ((16.0f * cb - 12.0f) * cb + 4.0f) * cb : sqrt(MrdBlMax(cb, 0.0f));
        return cb + (2.0f * cs - 1.0f) * (d - cb);
    }
    if (m == 8) return cs <= 0.5f ? 2.0f * cs * cb : 1.0f - 2.0f * (1.0f - cs) * (1.0f - cb);
    if (m == 9) return MrdBlDodge(cb, cs);
    if (m == 10) return MrdBlBurn(cb, cs);
    if (m == 11) return MrdBlMax(cb + cs - 1.0f, 0.0f);
    if (m == 12) return cs <= 0.5f ? MrdBlBurn(cb, 2.0f * cs) : MrdBlDodge(cb, 2.0f * cs - 1.0f);
    if (m == 13) return MrdBlMin(MrdBlMax(cb + 2.0f * cs - 1.0f, 0.0f), 1.0f);
    if (m == 14) return cs <= 0.5f ? MrdBlMin(cb, 2.0f * cs) : MrdBlMax(cb, 2.0f * cs - 1.0f);
    if (m == 15) return cb + cs >= 1.0f ? 1.0f : 0.0f;
    if (m == 16) return cb > cs ? cb - cs : cs - cb;
    if (m == 17) return cb + cs - 2.0f * cb * cs;
    if (m == 18) return MrdBlMin(cb, cs);
    if (m == 19) return MrdBlMax(cb, cs);
    if (m == 22) return cb / MrdBlMax(cs, 1e-4f);
    if (m == 23) return 0.5f * (cb + cs);
    return cs;
}

GF_DEVICE_FUNCTION float MrdBlLum(float r, float g, float b) { return 0.3f * r + 0.59f * g + 0.11f * b; }

GF_DEVICE_FUNCTION float4 MrdBlSetLum(float r, float g, float b, float l)
{
    float d = l - MrdBlLum(r, g, b);
    r += d;
    g += d;
    b += d;
    float L = MrdBlLum(r, g, b);
    float n = MrdBlMin(r, MrdBlMin(g, b));
    float x = MrdBlMax(r, MrdBlMax(g, b));
    if (n < 0.0f)
    {
        float s = L / MrdBlMax(L - n, 1e-12f);
        r = L + (r - L) * s;
        g = L + (g - L) * s;
        b = L + (b - L) * s;
    }
    if (x > 1.0f)
    {
        float s = (1.0f - L) / MrdBlMax(x - L, 1e-12f);
        r = L + (r - L) * s;
        g = L + (g - L) * s;
        b = L + (b - L) * s;
    }
    float4 o;
    o.z = r;
    o.y = g;
    o.x = b;
    o.w = 0.0f;
    return o;
}

GF_DEVICE_FUNCTION float MrdBlSat(float r, float g, float b)
{
    return MrdBlMax(r, MrdBlMax(g, b)) - MrdBlMin(r, MrdBlMin(g, b));
}

GF_DEVICE_FUNCTION float4 MrdBlSetSat(float r, float g, float b, float s)
{
    float mx = MrdBlMax(r, MrdBlMax(g, b));
    float mn = MrdBlMin(r, MrdBlMin(g, b));
    float4 o;
    o.w = 0.0f;
    if (mx > mn)
    {
        float k = s / (mx - mn);
        o.z = (r - mn) * k;
        o.y = (g - mn) * k;
        o.x = (b - mn) * k;
    }
    else
    {
        o.z = 0.0f;
        o.y = 0.0f;
        o.x = 0.0f;
    }
    return o;
}

/* B(Cb, Cs) for all three channels (RGB in .z .y .x). */
GF_DEVICE_FUNCTION float4 MrdBlBlend(int m, float br, float bg, float bb, float sr, float sg, float sb)
{
    float4 o;
    o.w = 0.0f;
    if (m == 20 || m == 21)
    {
        bool s = m == 20 ? MrdBlLum(sr, sg, sb) < MrdBlLum(br, bg, bb) : MrdBlLum(sr, sg, sb) > MrdBlLum(br, bg, bb);
        o.z = s ? sr : br;
        o.y = s ? sg : bg;
        o.x = s ? sb : bb;
        return o;
    }
    if (m == 24)
    {
        float4 t = MrdBlSetSat(sr, sg, sb, MrdBlSat(br, bg, bb));
        return MrdBlSetLum(t.z, t.y, t.x, MrdBlLum(br, bg, bb));
    }
    if (m == 25)
    {
        float4 t = MrdBlSetSat(br, bg, bb, MrdBlSat(sr, sg, sb));
        return MrdBlSetLum(t.z, t.y, t.x, MrdBlLum(br, bg, bb));
    }
    if (m == 26) return MrdBlSetLum(sr, sg, sb, MrdBlLum(br, bg, bb));
    if (m == 27) return MrdBlSetLum(br, bg, bb, MrdBlLum(sr, sg, sb));
    o.z = MrdBlChannel(m, br, sr);
    o.y = MrdBlChannel(m, bg, sg);
    o.x = MrdBlChannel(m, bb, sb);
    return o;
}

/* Darks/lights remap + saturation of an RGB triple (.z .y .x). */
GF_DEVICE_FUNCTION float4 MrdBlAdjust(float4 c, float d0, float d1, float d2, float l0, float l1, float l2,
                                      float sat)
{
    c.z = d0 + c.z * (l0 - d0);
    c.y = d1 + c.y * (l1 - d1);
    c.x = d2 + c.x * (l2 - d2);
    float l = 0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x;
    c.z = l + (c.z - l) * sat;
    c.y = l + (c.y - l) * sat;
    c.x = l + (c.x - l) * sat;
    return c;
}

/* One blended pixel (mirrors mrd::BlendPixel). */
GF_DEVICE_FUNCTION float4 MrdBlendPixel(float4 pa, float4 pb, int mode, int kind, int swp, float opacity,
                                        int useConst, float k0, float k1, float k2, int adjust,
                                        float dA0, float dA1, float dA2, float lA0, float lA1, float lA2,
                                        float satA, float dB0, float dB1, float dB2, float lB0, float lB1,
                                        float lB2, float satB)
{
    if (useConst)
    {
        pb.z = k0;
        pb.y = k1;
        pb.x = k2;
        pb.w = 1.0f;
    }
    float4 ca = pa;
    float4 cb = pb;
    if (adjust)
    {
        ca = MrdBlAdjust(ca, dA0, dA1, dA2, lA0, lA1, lA2, satA);
        cb = MrdBlAdjust(cb, dB0, dB1, dB2, lB0, lB1, lB2, satB);
    }
    float4 r;
    if (kind == 2)
    {
        float4 o = MrdBlBlend(mode, ca.z, ca.y, ca.x, cb.z, cb.y, cb.x);
        float w = opacity * pb.w;
        r.z = ca.z + (o.z - ca.z) * w;
        r.y = ca.y + (o.y - ca.y) * w;
        r.x = ca.x + (o.x - ca.x) * w;
        r.w = pa.w;
        return r;
    }
    float4 cs = swp ? ca : cb;
    float4 cd = swp ? cb : ca;
    float as = (swp ? pa.w : pb.w) * opacity;
    float ad = swp ? pb.w : pa.w;
    float4 o = MrdBlBlend(mode, cd.z, cd.y, cd.x, cs.z, cs.y, cs.x);
    float ao = as + ad * (1.0f - as);
    float inv = ao > 1e-9f ? 1.0f / ao : 0.0f;
    float w1 = as * (1.0f - ad);
    float w2 = as * ad;
    float w3 = (1.0f - as) * ad;
    r.z = (w1 * cs.z + w2 * o.z + w3 * cd.z) * inv;
    r.y = (w1 * cs.y + w2 * o.y + w3 * cd.y) * inv;
    r.x = (w1 * cs.x + w2 * o.x + w3 * cd.x) * inv;
    r.w = ao;
    return r;
}

/* Values — MUST match mrd::MrdBlendValues. */
#define MRD_BLEND_VALUES \
    ((int)(inAPitch))((int)(inBPitch))((int)(inDstPitch))((int)(in16f))((int)(inDstW))((int)(inDstH)) \
    ((int)(inAW))((int)(inAH))((int)(inBW))((int)(inBH))((int)(inOffAX))((int)(inOffAY)) \
    ((int)(inOffBX))((int)(inOffBY))((int)(inHasB))((int)(inMode))((int)(inKind))((int)(inSwap)) \
    ((float)(inOpacity))((int)(inUseConst))((float)(inK0))((float)(inK1))((float)(inK2)) \
    ((int)(inAdjust))((float)(inDA0))((float)(inDA1))((float)(inDA2))((float)(inLA0))((float)(inLA1)) \
    ((float)(inLA2))((float)(inSatA))((float)(inDB0))((float)(inDB1))((float)(inDB2))((float)(inLB0)) \
    ((float)(inLB1))((float)(inLB2))((float)(inSatB))

#endif  /* MRD_BLEND_DEVICE_H */
