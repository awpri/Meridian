/* Shared GPU mirror of the multi-stop gradient engine (mrd/gradstops.h,
** core/src/gradstops.cpp): the gradient parameter along the chosen shape, the
** premultiplied stop blend, dither, and the over-composite on the layer. Same
** statements, same order as the CPU. GENERATED ONCE by hand-run script (the 80
** stop scalars are mechanical); edit both mirrors together. Needs
** mrd_noise_device.h (MrdHash01). Include from inside a GF_DEVICE_TARGET_DEVICE
** block, after KernelCore.h. Constructs valid for Metal AND OpenCL only. */
#ifndef MRD_GRADSTOPS_DEVICE_H
#define MRD_GRADSTOPS_DEVICE_H

GF_DEVICE_FUNCTION float MrdGradStopsParam(int shape, int repeat, float sx, float sy, float ex, float ey, float lx, float ly)
{
    float exv = ex - sx;
    float eyv = ey - sy;
    float el2 = exv * exv + eyv * eyv > 1e-6f ? exv * exv + eyv * eyv : 1e-6f;
    float el = sqrt(el2);
    float dx = lx - sx;
    float dy = ly - sy;
    float t;
    if (shape == 2)
    {
        t = sqrt(dx * dx + dy * dy) / el;
    }
    else if (shape == 3)
    {
        float ang = (dx == 0.0f && dy == 0.0f) ? 0.0f : atan2(dy, dx);
        float ang0 = (exv == 0.0f && eyv == 0.0f) ? 0.0f : atan2(eyv, exv);
        t = (ang - ang0) * 0.15915494309189535f;
        t = t - floor(t);
    }
    else if (shape == 4)
    {
        t = fabs((dx * exv + dy * eyv) / el2);
    }
    else if (shape == 5)
    {
        float u = (dx * exv + dy * eyv) / el2;
        float v = (dx * -eyv + dy * exv) / el2;
        t = fabs(u) + fabs(v);
    }
    else
    {
        t = (dx * exv + dy * eyv) / el2;
    }
    if (repeat == 1)
    {
        t = t - floor(t);
    }
    else if (repeat == 2)
    {
        float m = t - 2.0f * floor(t * 0.5f);
        t = m > 1.0f ? 2.0f - m : m;
    }
    return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
}

/* The source pixel S (straight RGBA) in, the gradient composited over it out. */
GF_DEVICE_FUNCTION float4 MrdGradStopsPixel(float4 S, float lx, float ly, int shape, int repeat, int smoothMode, int nIn,
                                            float sx, float sy, float ex, float ey, float opacity, float dither,
                                          float p0, float r0, float g0, float b0, float a0,
                                          float p1, float r1, float g1, float b1, float a1,
                                          float p2, float r2, float g2, float b2, float a2,
                                          float p3, float r3, float g3, float b3, float a3,
                                          float p4, float r4, float g4, float b4, float a4,
                                          float p5, float r5, float g5, float b5, float a5,
                                          float p6, float r6, float g6, float b6, float a6,
                                          float p7, float r7, float g7, float b7, float a7,
                                          float p8, float r8, float g8, float b8, float a8,
                                          float p9, float r9, float g9, float b9, float a9,
                                          float p10, float r10, float g10, float b10, float a10,
                                          float p11, float r11, float g11, float b11, float a11,
                                          float p12, float r12, float g12, float b12, float a12,
                                          float p13, float r13, float g13, float b13, float a13,
                                          float p14, float r14, float g14, float b14, float a14,
                                          float p15, float r15, float g15, float b15, float a15)
{
    float sp[16];
    float sr[16];
    float sg[16];
    float sb[16];
    float sa[16];
    sp[0] = p0; sr[0] = r0; sg[0] = g0; sb[0] = b0; sa[0] = a0;
    sp[1] = p1; sr[1] = r1; sg[1] = g1; sb[1] = b1; sa[1] = a1;
    sp[2] = p2; sr[2] = r2; sg[2] = g2; sb[2] = b2; sa[2] = a2;
    sp[3] = p3; sr[3] = r3; sg[3] = g3; sb[3] = b3; sa[3] = a3;
    sp[4] = p4; sr[4] = r4; sg[4] = g4; sb[4] = b4; sa[4] = a4;
    sp[5] = p5; sr[5] = r5; sg[5] = g5; sb[5] = b5; sa[5] = a5;
    sp[6] = p6; sr[6] = r6; sg[6] = g6; sb[6] = b6; sa[6] = a6;
    sp[7] = p7; sr[7] = r7; sg[7] = g7; sb[7] = b7; sa[7] = a7;
    sp[8] = p8; sr[8] = r8; sg[8] = g8; sb[8] = b8; sa[8] = a8;
    sp[9] = p9; sr[9] = r9; sg[9] = g9; sb[9] = b9; sa[9] = a9;
    sp[10] = p10; sr[10] = r10; sg[10] = g10; sb[10] = b10; sa[10] = a10;
    sp[11] = p11; sr[11] = r11; sg[11] = g11; sb[11] = b11; sa[11] = a11;
    sp[12] = p12; sr[12] = r12; sg[12] = g12; sb[12] = b12; sa[12] = a12;
    sp[13] = p13; sr[13] = r13; sg[13] = g13; sb[13] = b13; sa[13] = a13;
    sp[14] = p14; sr[14] = r14; sg[14] = g14; sb[14] = b14; sa[14] = a14;
    sp[15] = p15; sr[15] = r15; sg[15] = g15; sb[15] = b15; sa[15] = a15;
    float t = MrdGradStopsParam(shape, repeat, sx, sy, ex, ey, lx, ly);
    int n = nIn < 1 ? 1 : (nIn > 16 ? 16 : nIn);
    float pr = sr[0] * sa[0];
    float pg = sg[0] * sa[0];
    float pb = sb[0] * sa[0];
    float pa = sa[0];
    for (int k = 0; k + 1 < n; ++k)
    {
        float t0 = sp[k];
        float t1 = sp[k + 1];
        if (t >= t0)
        {
            float f = t1 - t0 > 1e-6f ? (t - t0) / (t1 - t0) : 1.0f;
            f = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
            if (smoothMode != 0) f = f * f * (3.0f - 2.0f * f);
            float a1 = sa[k];
            float a2 = sa[k + 1];
            float r1 = sr[k] * a1;
            float r2 = sr[k + 1] * a2;
            float g1 = sg[k] * a1;
            float g2 = sg[k + 1] * a2;
            float b1 = sb[k] * a1;
            float b2 = sb[k + 1] * a2;
            pr = r1 + (r2 - r1) * f;
            pg = g1 + (g2 - g1) * f;
            pb = b1 + (b2 - b1) * f;
            pa = a1 + (a2 - a1) * f;
        }
    }
    float cr = pa > 1e-6f ? pr / pa : 0.0f;
    float cg = pa > 1e-6f ? pg / pa : 0.0f;
    float cb = pa > 1e-6f ? pb / pa : 0.0f;
    if (dither > 0.0f)
    {
        float dn = (MrdHash01((unsigned int)(int)floor(lx), (unsigned int)(int)floor(ly), 0x2545F491u) - 0.5f) * dither;
        cr += dn;
        cg += dn;
        cb += dn;
    }
    float ga = pa * opacity;
    float oa = ga + S.w * (1.0f - ga);
    float k2 = S.w * (1.0f - ga);
    float4 o;
    o.x = 0.0f;
    o.y = 0.0f;
    o.z = 0.0f;
    if (oa > 1e-6f)
    {
        float inv = 1.0f / oa;
        o.z = (cr * ga + S.z * k2) * inv;  /* BGRA: .z red, .y green, .x blue, .w alpha */
        o.y = (cg * ga + S.y * k2) * inv;
        o.x = (cb * ga + S.x * k2) * inv;
    }
    o.w = oa;
    return o;
}

/* MUST match mrd::MrdGradStopsValues. */
#define MRD_GRADSTOPS_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW))((int)(inSrcH))((int)(inDstW)) \
    ((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inShape))((int)(inRepeat))((int)(inSmooth)) \
    ((int)(inN))((float)(inLayerX0))((float)(inLayerY0))((float)(inSx))((float)(inSy))((float)(inEx)) \
    ((float)(inEy))((float)(inOpacity))((float)(inDither))((float)(inP0))((float)(inR0))((float)(inG0)) \
    ((float)(inB0))((float)(inA0))((float)(inP1))((float)(inR1))((float)(inG1))((float)(inB1)) \
    ((float)(inA1))((float)(inP2))((float)(inR2))((float)(inG2))((float)(inB2))((float)(inA2)) \
    ((float)(inP3))((float)(inR3))((float)(inG3))((float)(inB3))((float)(inA3))((float)(inP4)) \
    ((float)(inR4))((float)(inG4))((float)(inB4))((float)(inA4))((float)(inP5))((float)(inR5)) \
    ((float)(inG5))((float)(inB5))((float)(inA5))((float)(inP6))((float)(inR6))((float)(inG6)) \
    ((float)(inB6))((float)(inA6))((float)(inP7))((float)(inR7))((float)(inG7))((float)(inB7)) \
    ((float)(inA7))((float)(inP8))((float)(inR8))((float)(inG8))((float)(inB8))((float)(inA8)) \
    ((float)(inP9))((float)(inR9))((float)(inG9))((float)(inB9))((float)(inA9))((float)(inP10)) \
    ((float)(inR10))((float)(inG10))((float)(inB10))((float)(inA10))((float)(inP11))((float)(inR11)) \
    ((float)(inG11))((float)(inB11))((float)(inA11))((float)(inP12))((float)(inR12))((float)(inG12)) \
    ((float)(inB12))((float)(inA12))((float)(inP13))((float)(inR13))((float)(inG13))((float)(inB13)) \
    ((float)(inA13))((float)(inP14))((float)(inR14))((float)(inG14))((float)(inB14))((float)(inA14)) \
    ((float)(inP15))((float)(inR15))((float)(inG15))((float)(inB15))((float)(inA15))

#endif  /* MRD_GRADSTOPS_DEVICE_H */
