/* Shared GPU mirror of depth compositing (mrd/zcomp.h, core/src/zcomp.cpp):
** MrdZMask (the two depth maps -> the front matte w in .x and the depth
** difference in .y), MrdZComp (A, B, the matte -> dst). Same statements,
** same order as the CPU. */
#ifndef MRD_ZCOMP_DEVICE_H
#define MRD_ZCOMP_DEVICE_H

GF_DEVICE_FUNCTION float4 MrdZTap(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int has, bool is16f, int x,
                                  int y)
{
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    if (has == 0 || x < 0 || y < 0 || x >= w || y >= h) return z;
    return ReadFloat4(img, y * pitch + x, is16f);
}

GF_DEVICE_FUNCTION float MrdZDepth(float4 p, int has, int invert)
{
    if (has == 0) return 1.0f;
    float d = (0.2126f * p.z + 0.7152f * p.y + 0.0722f * p.x) * p.w;
    d = d < 0.0f ? 0.0f : (d > 1.0f ? 1.0f : d);
    return invert != 0 ? 1.0f - d : d;
}

GF_DEVICE_FUNCTION float MrdZFront(float da, float db, float offset, float soft)
{
    float t = db - (da + offset);
    if (soft <= 0.0f) return t >= 0.0f ? 1.0f : 0.0f;
    float u = (t + soft) / (2.0f * soft);
    u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
    return u * u * (3.0f - 2.0f * u);
}

/* Premultiplied top over bottom (BGRA straight in; premultiplied rgb out, .w alpha). */
GF_DEVICE_FUNCTION float4 MrdZOver(float4 t, float4 b)
{
    float4 o;
    o.w = t.w + b.w * (1.0f - t.w);
    o.z = t.z * t.w + b.z * b.w * (1.0f - t.w);
    o.y = t.y * t.w + b.y * b.w * (1.0f - t.w);
    o.x = t.x * t.w + b.x * b.w * (1.0f - t.w);
    return o;
}

GF_DEVICE_FUNCTION float4 MrdZCompPixel(float4 pa, float4 pb, float w, float t, int show)
{
    float4 o;
    if (show == 2)
    {
        o.x = w; o.y = w; o.z = w; o.w = 1.0f;
        return o;
    }
    if (show == 3)
    {
        float v = 0.5f + t;
        v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        o.x = v; o.y = v; o.z = v; o.w = 1.0f;
        return o;
    }
    float4 ab = MrdZOver(pa, pb);
    float4 ba = MrdZOver(pb, pa);
    float oa = w * ab.w + (1.0f - w) * ba.w;
    float inv = oa > 1e-6f ? 1.0f / oa : 0.0f;
    o.z = (w * ab.z + (1.0f - w) * ba.z) * inv;
    o.y = (w * ab.y + (1.0f - w) * ba.y) * inv;
    o.x = (w * ab.x + (1.0f - w) * ba.x) * inv;
    o.w = oa;
    return o;
}

/* MUST match mrd::MrdZCompValues. */
#define MRD_ZCOMP_VALUES \
    ((int)(inAPitch))((int)(inBPitch))((int)(inDaPitch))((int)(inDbPitch))((int)(inMPitch))((int)(inDstPitch)) \
    ((int)(in16f))((int)(inAW))((int)(inAH))((int)(inBW))((int)(inBH))((int)(inDaW))((int)(inDaH))((int)(inDbW)) \
    ((int)(inDbH))((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inOffBX))((int)(inOffBY)) \
    ((int)(inOffDaX))((int)(inOffDaY))((int)(inOffDbX))((int)(inOffDbY))((int)(inHasB))((int)(inHasDa)) \
    ((int)(inHasDb))((int)(inInvert))((int)(inShow))((float)(inOffset))((float)(inSoft))

#endif  /* MRD_ZCOMP_DEVICE_H */
