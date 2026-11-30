/* Shared GPU mirror of the motion-transition engine (mrd/motion.h,
** core/src/motion.cpp). Statement-for-statement, same order; change both
** together. The per-pixel loop (MotionPixel) is the MrdMotion kernel body in
** each motion effect's .kernel (it holds the key maps in local arrays).
** BGRA: .x b .y g .z r .w a. Needs mrd_warp_device.h (MrdWarpSample) and
** mrd_noise_device.h (MrdHash01) included first. */
#ifndef MRD_MOTION_DEVICE_H
#define MRD_MOTION_DEVICE_H

GF_DEVICE_FUNCTION float MrdMotionEase(int id, float v)
{
    v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    if (id == 2) return v * v * (3.0f - 2.0f * v);
    if (id == 3) return v * v;
    if (id == 4) return 1.0f - (1.0f - v) * (1.0f - v);
    return v;
}

GF_DEVICE_FUNCTION float MrdMoCov(float m0, float m1, float m2, float m3, float m4, float m5, float m6,
                                  float m7, float m8, float lx, float ly, float lw, float lh)
{
    float w = m6 * lx + m7 * ly + m8;
    if (w <= 1e-6f) return 0.0f;
    float iw = 1.0f / w;
    float sx = (m0 * lx + m1 * ly + m2) * iw;
    float sy = (m3 * lx + m4 * ly + m5) * iw;
    float ax = m0 - sx * m6;
    float ay = m1 - sx * m7;
    float bx = m3 - sy * m6;
    float by = m4 - sy * m7;
    float gx = sqrt(ax * ax + ay * ay) * iw;
    float gy = sqrt(bx * bx + by * by) * iw;
    float ex = (sx < lw - sx ? sx : lw - sx) / (gx > 1e-6f ? gx : 1e-6f);
    float ey = (sy < lh - sy ? sy : lh - sy) / (gy > 1e-6f ? gy : 1e-6f);
    float d = (ex < ey ? ex : ey) + 0.5f;
    return d < 0.0f ? 0.0f : (d > 1.0f ? 1.0f : d);
}

/* One card tap, premultiplied (.z r .y g .x b .w a, all x alpha x coverage). */
GF_DEVICE_FUNCTION float4 MrdMoTap(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, bool is16f,
                                   float x0, float y0, float m0, float m1, float m2, float m3, float m4,
                                   float m5, float m6, float m7, float m8, float lx, float ly, float lw,
                                   float lh)
{
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    float cov = MrdMoCov(m0, m1, m2, m3, m4, m5, m6, m7, m8, lx, ly, lw, lh);
    if (cov <= 0.0f) return z;
    float iw = 1.0f / (m6 * lx + m7 * ly + m8);
    float sx = (m0 * lx + m1 * ly + m2) * iw;
    float sy = (m3 * lx + m4 * ly + m5) * iw;
    float4 c = MrdWarpSample(img, pitch, w, h, sx - x0, sy - y0, 4, is16f);
    float k = c.w * cov;
    float4 o;
    o.x = c.x * k; o.y = c.y * k; o.z = c.z * k; o.w = k;
    return o;
}

GF_DEVICE_FUNCTION float4 MrdMoSplitTap(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, bool is16f,
                                        float x0, float y0, float m0, float m1, float m2, float m3, float m4,
                                        float m5, float m6, float m7, float m8, float lx, float ly, float lw,
                                        float lh, float splitX, float splitY)
{
    float4 g = MrdMoTap(img, pitch, w, h, is16f, x0, y0, m0, m1, m2, m3, m4, m5, m6, m7, m8, lx, ly, lw, lh);
    if (splitX == 0.0f && splitY == 0.0f) return g;
    float4 r = MrdMoTap(img, pitch, w, h, is16f, x0, y0, m0, m1, m2, m3, m4, m5, m6, m7, m8, lx + splitX,
                        ly + splitY, lw, lh);
    float4 b = MrdMoTap(img, pitch, w, h, is16f, x0, y0, m0, m1, m2, m3, m4, m5, m6, m7, m8, lx - splitX,
                        ly - splitY, lw, lh);
    float al = g.w > r.w ? g.w : r.w;
    al = al > b.w ? al : b.w;
    float4 o;
    o.z = r.z; o.y = g.y; o.x = b.x; o.w = al;
    return o;
}

GF_DEVICE_FUNCTION float MrdMotionStripOffset(float lx, float ly, float u, float p0, float p1, float p2,
                                              float p3, float p4, float p7, float p8, float p9, float p10,
                                              int order, int dirMode, int ease, unsigned int salt)
{
    float perp = (lx - p3) * (-p1) + (ly - p4) * p0;
    float kf = floor(perp / p2);
    int k = (int)kf;
    float q = (kf - p9) / (p10 > 1.0f ? p10 : 1.0f);
    q = q < 0.0f ? 0.0f : (q > 1.0f ? 1.0f : q);
    float r = q;
    if (order == 2) r = 1.0f - q;
    else if (order == 3) r = fabs(2.0f * q - 1.0f);
    else if (order == 4) r = 1.0f - fabs(2.0f * q - 1.0f);
    else if (order == 5) r = MrdHash01((unsigned int)k, salt, 0x68E31DA4u);
    float e = MrdMotionEase(ease, (u - r * p7) / (1.0f - p7));
    float sg = 1.0f;
    if (dirMode == 2) sg = (k & 1) != 0 ? -1.0f : 1.0f;
    else if (dirMode == 3) sg = MrdHash01((unsigned int)k, salt, 0x2C1B3C6Du) < 0.5f ? -1.0f : 1.0f;
    return sg * e * p8;
}

/* Parallax strips (mode 3; mirrors MoParallax): A as the base, three strip
** layers composited far to near. Straight out. */
GF_DEVICE_FUNCTION float4 MrdMoParallax(GF_PTR_READ_ONLY(float4) imgA, int aPitch, int aW, int aH,
                                        GF_PTR_READ_ONLY(float4) imgB, int bPitch, int bW, int bH, int hasB,
                                        bool is16f, float4 da, float lx, float ly, float xa0, float ya0,
                                        float xb0, float yb0, float lw, float lh, float p0, float p1, float p2,
                                        float p3, float p4, float p5, float p6, float p7, float p8, float p9,
                                        float p10, float p11, float p12, int variant, unsigned int salt)
{
    float o0 = da.z * da.w;
    float o1 = da.y * da.w;
    float o2 = da.x * da.w;
    float o3 = da.w;
    float nx = -p1;
    float ny = p0;
    for (int l = 0; l < 3; ++l)
    {
        float pitch = p2 * (0.6f + 0.2f * (float)l);
        float drift = p6 * (0.5f + 0.5f * (float)l);
        float wv = (lx - p3) * nx + (ly - p4) * ny + drift;
        float kf = floor(wv / pitch);
        unsigned int uk = (unsigned int)(int)kf;
        unsigned int ls = salt + (unsigned int)l * 0x9E3779B9u;
        float wc = (kf + 0.5f) * pitch;
        float lc = wv - wc;
        float g = MrdMotionEase(2, (p5 - MrdHash01(uk, 3u, ls) * p11) / (1.0f - p11));
        float hw;
        float keep;
        if (variant == 1)
        {
            hw = (0.5f * pitch + 1.0f) * g;
            keep = 1.0f - g;
        }
        else
        {
            hw = MrdHash01(uk, 1u, ls) < p10 ? 0.5f * pitch * (0.35f + 0.65f * MrdHash01(uk, 2u, ls)) * p9 * g : 0.0f;
            keep = 1.0f;
        }
        float al = lc < 0.0f ? -lc : lc;
        float cov = hw - al + 0.5f;
        cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
        cov = cov * (2.0f * hw < 1.0f ? 2.0f * hw : 1.0f);
        if (cov <= 0.0f) continue;
        float sOff = p7 * (0.4f + 0.3f * (float)l) * (2.0f * MrdHash01(uk, 4u, ls) - 1.0f) * keep;
        float bend = p8 * (0.6f + 0.2f * (float)l) * keep;
        float cc = -nx * p3 - ny * p4 + drift - wc;
        float m0 = 1.0f - bend * nx * nx;
        float m1 = -bend * nx * ny;
        float m2 = p0 * sOff - bend * nx * cc;
        float m3 = -bend * ny * nx;
        float m4 = 1.0f - bend * ny * ny;
        float m5 = p1 * sOff - bend * ny * cc;
        float4 tap;
        tap.x = 0.0f; tap.y = 0.0f; tap.z = 0.0f; tap.w = 0.0f;
        if (variant == 1)
        {
            if (hasB != 0) tap = MrdMoTap(imgB, bPitch, bW, bH, is16f, xb0, yb0, m0, m1, m2, m3, m4, m5, 0.0f, 0.0f, 1.0f, lx, ly, lw, lh);
        }
        else
        {
            tap = MrdMoTap(imgA, aPitch, aW, aH, is16f, xa0, ya0, m0, m1, m2, m3, m4, m5, 0.0f, 0.0f, 1.0f, lx, ly, lw, lh);
        }
        float ed = hw - al;
        float hl = p12 * keep * exp(-0.5f * ed * ed) * tap.w;
        o0 = (tap.z + hl) * cov + o0 * (1.0f - cov);
        o1 = (tap.y + hl) * cov + o1 * (1.0f - cov);
        o2 = (tap.x + hl) * cov + o2 * (1.0f - cov);
        o3 = tap.w * cov + o3 * (1.0f - cov);
    }
    float4 o;
    o.x = 0.0f; o.y = 0.0f; o.z = 0.0f; o.w = 0.0f;
    if (o3 <= 1e-9f) return o;
    float r = 1.0f / o3;
    o.z = o0 * r; o.y = o1 * r; o.x = o2 * r; o.w = o3 < 1.0f ? o3 : 1.0f;
    return o;
}

#define MRD_MOTION_VALUES \
    ((int)(inAPitch))((int)(inBPitch))((int)(inDstPitch))((int)(in16f))((int)(inDstW))((int)(inDstH)) \
    ((int)(inAW))((int)(inAH))((int)(inBW))((int)(inBH))((int)(inOffAX))((int)(inOffAY)) \
    ((int)(inOffBX))((int)(inOffBY))((int)(inHasB)) \
    ((float)(inLayerX0))((float)(inLayerY0))((float)(inLw))((float)(inLh)) \
    ((int)(inMode))((int)(inComp))((int)(inSamples))((int)(inStatics))((int)(inEase)) \
    ((int)(inI0))((int)(inI1))((int)(inSalt)) \
    ((float)(inMix))((float)(inSplitX))((float)(inSplitY)) \
    MRD_MOTION_KEYS(inKa) MRD_MOTION_KEYS(inKb) \
    ((float)(inP0))((float)(inP1))((float)(inP2))((float)(inP3))((float)(inP4))((float)(inP5)) \
    ((float)(inP6))((float)(inP7))((float)(inP8))((float)(inP9))((float)(inP10))((float)(inP11)) \
    ((float)(inP12))((float)(inP13))((float)(inP14))((float)(inP15))

#define MRD_MOTION_KEYS(N) \
    ((float)(N##0))((float)(N##1))((float)(N##2))((float)(N##3))((float)(N##4))((float)(N##5)) \
    ((float)(N##6))((float)(N##7))((float)(N##8))((float)(N##9))((float)(N##10))((float)(N##11)) \
    ((float)(N##12))((float)(N##13))((float)(N##14))((float)(N##15))((float)(N##16))((float)(N##17)) \
    ((float)(N##18))((float)(N##19))((float)(N##20))((float)(N##21))((float)(N##22))((float)(N##23)) \
    ((float)(N##24))((float)(N##25))((float)(N##26))((float)(N##27))((float)(N##28))((float)(N##29)) \
    ((float)(N##30))((float)(N##31))((float)(N##32))((float)(N##33))((float)(N##34))((float)(N##35))

#endif  /* MRD_MOTION_DEVICE_H */
