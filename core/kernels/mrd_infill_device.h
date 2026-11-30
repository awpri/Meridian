/* Shared GPU mirror of spatial infill (mrd/infill.h, core/src/infill.cpp): the
** push-pull pyramid, one pass per level. Worlds hold C (premultiplied) and W
** (keep weight in .x); F is the pulled fill. Same statements, same order. */
#ifndef MRD_INFILL_DEVICE_H
#define MRD_INFILL_DEVICE_H

GF_DEVICE_FUNCTION float4 MrdITap(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int has, bool is16f, int x,
                                  int y)
{
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    if (has == 0 || x < 0 || y < 0 || x >= w || y >= h) return z;
    return ReadFloat4(img, y * pitch + x, is16f);
}

GF_DEVICE_FUNCTION float MrdISmooth(float e0, float e1, float x)
{
    if (e1 <= e0) return x < e0 ? 0.0f : 1.0f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

GF_DEVICE_FUNCTION float MrdInfillWeight(GF_PTR_READ_ONLY(float4) src, int spitch, int sw, int sh,
                                         GF_PTR_READ_ONLY(float4) matte, int mpitch, int mw, int mh, int hasMatte,
                                         bool is16f, int fillAlpha, int useAlpha, int invert, float thr, float soft,
                                         int expand, int sx0, int sy0, int mx0, int my0, int lx, int ly)
{
    if (fillAlpha != 0) return MrdITap(src, spitch, sw, sh, 1, is16f, lx - sx0, ly - sy0).w;
    if (hasMatte == 0) return 1.0f;
    int e = expand < 0 ? 0 : (expand > 8 ? 8 : expand);
    float hole = 0.0f;
    for (int dy = -e; dy <= e; ++dy)
        for (int dx = -e; dx <= e; ++dx)
        {
            float4 m = MrdITap(matte, mpitch, mw, mh, 1, is16f, lx + dx - mx0, ly + dy - my0);
            float v = useAlpha != 0 ? m.w : (0.2126f * m.z + 0.7152f * m.y + 0.0722f * m.x) * m.w;
            if (invert != 0) v = 1.0f - v;
            float hh = MrdISmooth(thr - soft, thr + soft, v);
            hole = hh > hole ? hh : hole;
        }
    return 1.0f - hole;
}

/* Bilinear parent F at child pixel (x, y), then C + (1 - W) x that. */
GF_DEVICE_FUNCTION float4 MrdInfillPull(GF_PTR_READ_ONLY(float4) C, int cpitch, GF_PTR_READ_ONLY(float4) W,
                                        int wpitch, GF_PTR_READ_ONLY(float4) Fp, int fpitch, int pw, int ph,
                                        bool is16f, int x, int y)
{
    float fx = ((float)x + 0.5f) * 0.5f - 0.5f;
    float fy = ((float)y + 0.5f) * 0.5f - 0.5f;
    float x0f = floor(fx);
    float y0f = floor(fy);
    float tx = fx - x0f;
    float ty = fy - y0f;
    int x0 = (int)x0f;
    int y0 = (int)y0f;
    int x1 = x0 + 1;
    int y1 = y0 + 1;
    x0 = x0 < 0 ? 0 : (x0 > pw - 1 ? pw - 1 : x0);
    x1 = x1 < 0 ? 0 : (x1 > pw - 1 ? pw - 1 : x1);
    y0 = y0 < 0 ? 0 : (y0 > ph - 1 ? ph - 1 : y0);
    y1 = y1 < 0 ? 0 : (y1 > ph - 1 ? ph - 1 : y1);
    float4 a00 = ReadFloat4(Fp, y0 * fpitch + x0, is16f);
    float4 a10 = ReadFloat4(Fp, y0 * fpitch + x1, is16f);
    float4 a01 = ReadFloat4(Fp, y1 * fpitch + x0, is16f);
    float4 a11 = ReadFloat4(Fp, y1 * fpitch + x1, is16f);
    float w00 = (1.0f - tx) * (1.0f - ty);
    float w10 = tx * (1.0f - ty);
    float w01 = (1.0f - tx) * ty;
    float w11 = tx * ty;
    float4 up;
    up.x = a00.x * w00 + a10.x * w10 + a01.x * w01 + a11.x * w11;
    up.y = a00.y * w00 + a10.y * w10 + a01.y * w01 + a11.y * w11;
    up.z = a00.z * w00 + a10.z * w10 + a01.z * w01 + a11.z * w11;
    up.w = a00.w * w00 + a10.w * w10 + a01.w * w01 + a11.w * w11;
    float4 c = ReadFloat4(C, y * cpitch + x, is16f);
    float k = 1.0f - ReadFloat4(W, y * wpitch + x, is16f).x;
    float4 o;
    o.x = c.x + k * up.x;
    o.y = c.y + k * up.y;
    o.z = c.z + k * up.z;
    o.w = c.w + k * up.w;
    return o;
}

/* MUST match mrd::MrdInfillValues. */
#define MRD_INFILL_VALUES \
    ((int)(inAPitch))((int)(inBPitch))((int)(inCPitch))((int)(inDPitch))((int)(in16f))((int)(inAW))((int)(inAH)) \
    ((int)(inBW))((int)(inBH))((int)(inW0))((int)(inH0))((int)(inW1))((int)(inH1))((int)(inDstW))((int)(inDstH)) \
    ((int)(inSx0))((int)(inSy0))((int)(inMx0))((int)(inMy0))((int)(inHasMatte))((int)(inFillAlpha)) \
    ((int)(inUseAlpha))((int)(inInvert))((int)(inExpand))((int)(inShow))((float)(inThr))((float)(inSoft)) \
    ((float)(inLayerX0))((float)(inLayerY0))

#endif  /* MRD_INFILL_DEVICE_H */
