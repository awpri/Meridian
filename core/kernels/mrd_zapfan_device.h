/* Shared GPU mirror of the zap-fan engine (mrd/zapfan.h, core/src/zapfan.cpp):
** MrdZapFanPoints (one thread per bolt: its edge point + outward normal ->
** pixel k of a 1-row world (x, y, nx, ny); x = 1e29 when off) and MrdZapFan
** (the pixels). Same statements, same order as the CPU. Needs
** mrd_noise_device.h and mrd_gather_device.h (MrdGZapSeg, MrdGLightOver). */
#ifndef MRD_ZAPFAN_DEVICE_H
#define MRD_ZAPFAN_DEVICE_H

GF_DEVICE_FUNCTION int MrdZapFanGridPos(int i, int g, int len) { return ((2 * i + 1) * len) / (2 * g); }

GF_DEVICE_FUNCTION float MrdZapFanValue(GF_PTR_READ_ONLY(float4) obj, int pitch, int w, int h, int has, bool is16f,
                                        int useLuma, int blur, int ox0, int oy0, int lx, int ly)
{
    int b = blur < 0 ? 0 : (blur > 4 ? 4 : blur);
    float s = 0.0f;
    for (int dy = -b; dy <= b; ++dy)
        for (int dx = -b; dx <= b; ++dx)
        {
            int tx = lx + dx - ox0;
            int ty = ly + dy - oy0;
            if (has == 0 || tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
            float4 c = ReadFloat4(obj, ty * pitch + tx, is16f);
            s += useLuma != 0 ? (0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x) * c.w : c.w;
        }
    return s / (float)((2 * b + 1) * (2 * b + 1));
}

GF_DEVICE_FUNCTION float2 MrdZapFanEdge(GF_PTR_READ_ONLY(float4) obj, int pitch, int w, int h, int has, bool is16f,
                                        int useLuma, int blur, int ox0, int oy0, int lx, int ly)
{
    int hh = (blur < 0 ? 0 : (blur > 4 ? 4 : blur)) + 1;
    float2 e;
    e.x = MrdZapFanValue(obj, pitch, w, h, has, is16f, useLuma, blur, ox0, oy0, lx + hh, ly) -
          MrdZapFanValue(obj, pitch, w, h, has, is16f, useLuma, blur, ox0, oy0, lx - hh, ly);
    e.y = MrdZapFanValue(obj, pitch, w, h, has, is16f, useLuma, blur, ox0, oy0, lx, ly + hh) -
          MrdZapFanValue(obj, pitch, w, h, has, is16f, useLuma, blur, ox0, oy0, lx, ly - hh);
    return e;
}

GF_DEVICE_FUNCTION float4 MrdZapFanPoint(GF_PTR_READ_ONLY(float4) obj, int pitch, int w, int h, int has, bool is16f,
                                         int useLuma, int blur, float thr, int gx, int gy, int lw, int lh, int ox0,
                                         int oy0, int k, unsigned int salt)
{
    float best = -1.0f;
    float4 o;
    o.x = 1e29f;
    o.y = 0.0f;
    o.z = 0.0f;
    o.w = 0.0f;
    for (int j = 0; j < gy; ++j)
    {
        int ly = MrdZapFanGridPos(j, gy, lh);
        for (int i = 0; i < gx; ++i)
        {
            int lx = MrdZapFanGridPos(i, gx, lw);
            float2 e = MrdZapFanEdge(obj, pitch, w, h, has, is16f, useLuma, blur, ox0, oy0, lx, ly);
            float m = sqrt(e.x * e.x + e.y * e.y);
            if (m < thr || m <= 1e-6f) continue;
            float sc = MrdHash01((unsigned int)k, (unsigned int)(j * gx + i), salt);
            if (sc > best)
            {
                best = sc;
                o.x = (float)lx + 0.5f;
                o.y = (float)ly + 0.5f;
                o.z = -e.x / m;
                o.w = -e.y / m;
            }
        }
    }
    return o;
}

/* Pixel (x, y) of dst: light over the layer, or the edge view (show 2). */
GF_DEVICE_FUNCTION float4 MrdZapFanPixel(GF_PTR_READ_ONLY(float4) src, int spitch, int sw, int sh,
                                         GF_PTR_READ_ONLY(float4) obj, int opitch, int ow, int oh, int hasObj,
                                         GF_PTR_READ_ONLY(float4) pts, bool is16f, int x, int y, int offX, int offY,
                                         int ox0, int oy0, int mode, int n, int useLuma, int blur, float thr,
                                         float px, float py, float len, float spread, float amp, float cell,
                                         float tau, float gain, int oct, float wcIn, float wgIn, float ci, float gi,
                                         float colR, float colG, float colB, int only, int show, unsigned int salt,
                                         float layerX0, float layerY0)
{
    int nb = n < 1 ? 1 : (n > 16 ? 16 : n);
    float wc = wcIn > 1e-3f ? wcIn : 1e-3f;
    float wg = wgIn > 1e-3f ? wgIn : 1e-3f;
    float reach = amp * 1.1f + 8.0f * wg + 4.0f * wc + 2.0f;
    int sx = x + offX;
    int sy = y + offY;
    float4 S;
    S.x = 0.0f; S.y = 0.0f; S.z = 0.0f; S.w = 0.0f;
    if (sx >= 0 && sy >= 0 && sx < sw && sy < sh) S = ReadFloat4(src, sy * spitch + sx, is16f);
    float lx = layerX0 + (float)x + 0.5f;
    float ly = layerY0 + (float)y + 0.5f;
    if (show == 2)
    {
        float2 e = MrdZapFanEdge(obj, opitch, ow, oh, hasObj, is16f, useLuma, blur, ox0, oy0, (int)layerX0 + x,
                                 (int)layerY0 + y);
        float m = sqrt(e.x * e.x + e.y * e.y);
        float v = m >= thr && m > 1e-6f ? 1.0f : 0.5f * (m < 1.0f ? m : 1.0f);
        float4 g;
        g.x = v; g.y = v; g.z = v; g.w = 1.0f;
        return g;
    }
    float gs = 0.0f;
    float cs = 0.0f;
    for (int k = 0; k < nb; ++k)
    {
        float4 e = ReadFloat4(pts, k, is16f);
        if (e.x >= 1e28f) continue;
        unsigned int uk = (unsigned int)k;
        unsigned int sb = salt + uk * 0x9E3779B9u;
        float k0 = MrdHash01(uk, 3u, salt) * 97.0f;
        float br = 0.7f + 0.3f * MrdHash01(uk, 4u, salt);
        float ax;
        float ay;
        float bx;
        float by;
        int pin;
        if (mode == 2)
        {
            float t = (2.0f * MrdHash01(uk, 5u, salt) - 1.0f) * spread;
            float ct = cos(t);
            float st = sin(t);
            float dxn = e.z * ct - e.w * st;
            float dyn = e.z * st + e.w * ct;
            float L0 = len * (0.5f + 0.5f * MrdHash01(uk, 6u, salt));
            ax = e.x;
            ay = e.y;
            bx = ax + dxn * L0;
            by = ay + dyn * L0;
            pin = 1;
        }
        else
        {
            ax = px;
            ay = py;
            bx = e.x;
            by = e.y;
            pin = 0;
        }
        float vx = bx - ax;
        float vy = by - ay;
        float L = sqrt(vx * vx + vy * vy);
        if (L <= 1e-3f) continue;
        float2 z = MrdGZapSeg(lx, ly, ax, ay, vx / L, vy / L, L, 0.0f, L, amp, cell, k0, tau, sb, oct, gain, pin,
                              reach);
        if (z.x >= 1e29f) continue;
        float fade = pin == 1 ? 1.0f - 0.6f * z.y : 1.0f;
        gs += exp(-z.x / wg) * br * fade;
        cs += exp(-z.x * z.x / (2.0f * wc * wc)) * br * fade;
    }
    return MrdGLightOver(S, gs * gi * colR + cs * ci, gs * gi * colG + cs * ci, gs * gi * colB + cs * ci, only);
}

/* MUST match mrd::MrdZapFanValues. */
#define MRD_ZAPFAN_VALUES \
    ((int)(inSrcPitch))((int)(inObjPitch))((int)(inPPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW)) \
    ((int)(inSrcH))((int)(inObjW))((int)(inObjH))((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY)) \
    ((int)(inOx0))((int)(inOy0))((int)(inHasObj))((int)(inMode))((int)(inN))((int)(inUseLuma))((int)(inBlur)) \
    ((int)(inGx))((int)(inGy))((int)(inLw))((int)(inLh))((int)(inOct))((int)(inOnly))((int)(inShow)) \
    ((int)(inSalt))((float)(inThr))((float)(inPx))((float)(inPy))((float)(inLen))((float)(inSpread)) \
    ((float)(inAmp))((float)(inCell))((float)(inTau))((float)(inGain))((float)(inWc))((float)(inWg)) \
    ((float)(inCi))((float)(inGi))((float)(inColR))((float)(inColG))((float)(inColB))((float)(inLayerX0)) \
    ((float)(inLayerY0))

#endif  /* MRD_ZAPFAN_DEVICE_H */
