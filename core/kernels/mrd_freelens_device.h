/* Shared GPU mirror of the free-lens engine (mrd/freelens.h, core/src/freelens.cpp):
** six designed elements on the light-pivot axis, light over the layer. Same
** statements, same order as the CPU. Needs mrd_gather_device.h (MrdGLightOver). */
#ifndef MRD_FREELENS_DEVICE_H
#define MRD_FREELENS_DEVICE_H

GF_DEVICE_FUNCTION float MrdLensShape(int kind, int sides, float softIn, float rot, float dx, float dy, float s)
{
    float sz = s > 1e-3f ? s : 1e-3f;
    float r = sqrt(dx * dx + dy * dy) / sz;
    float soft = softIn < 0.0f ? 0.0f : (softIn > 1.0f ? 1.0f : softIn);
    if (kind == 2) return exp(-2.0f * r * r);
    if (kind == 3 || kind == 5)
    {
        float q = r;
        if (kind == 5)
        {
            int n = sides < 3 ? 3 : (sides > 12 ? 12 : sides);
            float md = -1e30f;
            for (int k = 0; k < n; ++k)
            {
                float th = rot + ((float)k + 0.5f) * 6.28318530717958647692f / (float)n;
                float d = dx * cos(th) + dy * sin(th);
                md = d > md ? d : md;
            }
            q = md / (sz * cos(3.14159265358979f / (float)n));
        }
        float e0 = 1.0f - soft;
        if (q >= 1.0f) return 0.0f;
        if (q <= e0) return 1.0f;
        float t = (q - e0) / (1.0f - e0);
        return 1.0f - t * t * (3.0f - 2.0f * t);
    }
    if (kind == 4)
    {
        float w = soft > 0.02f ? soft : 0.02f;
        float b = 1.0f - fabs(r - 1.0f) / w;
        return b > 0.0f ? b * b : 0.0f;
    }
    if (kind == 6)
    {
        float ca = cos(rot);
        float sa = sin(rot);
        float al = (dx * ca + dy * sa) / sz;
        float ac = (-dx * sa + dy * ca) / (0.02f * sz + 0.5f);
        return exp(-2.0f * al * al) * exp(-2.0f * ac * ac);
    }
    if (kind == 7)
    {
        int n = sides < 3 ? 3 : (sides > 12 ? 12 : sides);
        float ang = atan2(dy, dx) - rot;
        float c = fabs(cos(0.5f * (float)n * ang));
        return pow(c, 2.0f + 30.0f * (1.0f - soft)) * exp(-r);
    }
    return 0.0f;
}

/* One element's (r, g, b) contribution at layer point (lx, ly), in .x .y .z. */
GF_DEVICE_FUNCTION float4 MrdLensElement(int kind, int sides, float pos, float size, float soft, float inten,
                                         float cr, float cg, float cb, float rot, float disp, float lxL, float lyL,
                                         float pxL, float pyL, float bright, float lx, float ly)
{
    float4 o;
    o.x = 0.0f; o.y = 0.0f; o.z = 0.0f; o.w = 0.0f;
    if (kind <= 1 || inten == 0.0f) return o;
    float cx = lxL + (pxL - lxL) * pos;
    float cy = lyL + (pyL - lyL) * pos;
    float dx = lx - cx;
    float dy = ly - cy;
    float k2 = inten * bright;
    o.x = MrdLensShape(kind, sides, soft, rot, dx, dy, size * (1.0f - disp)) * cr * k2;
    o.y = MrdLensShape(kind, sides, soft, rot, dx, dy, size) * cg * k2;
    o.z = MrdLensShape(kind, sides, soft, rot, dx, dy, size * (1.0f + disp)) * cb * k2;
    return o;
}

/* MUST match mrd::MrdFreeLensValues. */
#define MRD_FREELENS_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW))((int)(inSrcH))((int)(inDstW)) \
    ((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inOnly))((int)(inK0))((int)(inN0))((int)(inK1)) \
    ((int)(inN1))((int)(inK2))((int)(inN2))((int)(inK3))((int)(inN3))((int)(inK4))((int)(inN4))((int)(inK5)) \
    ((int)(inN5))((float)(inLx))((float)(inLy))((float)(inPx))((float)(inPy))((float)(inBright)) \
    ((float)(inLayerX0))((float)(inLayerY0))((float)(inPos0))((float)(inSz0))((float)(inSo0))((float)(inIn0)) \
    ((float)(inR0))((float)(inG0))((float)(inB0))((float)(inRot0))((float)(inDs0))((float)(inPos1)) \
    ((float)(inSz1))((float)(inSo1))((float)(inIn1))((float)(inR1))((float)(inG1))((float)(inB1)) \
    ((float)(inRot1))((float)(inDs1))((float)(inPos2))((float)(inSz2))((float)(inSo2))((float)(inIn2)) \
    ((float)(inR2))((float)(inG2))((float)(inB2))((float)(inRot2))((float)(inDs2))((float)(inPos3)) \
    ((float)(inSz3))((float)(inSo3))((float)(inIn3))((float)(inR3))((float)(inG3))((float)(inB3)) \
    ((float)(inRot3))((float)(inDs3))((float)(inPos4))((float)(inSz4))((float)(inSo4))((float)(inIn4)) \
    ((float)(inR4))((float)(inG4))((float)(inB4))((float)(inRot4))((float)(inDs4))((float)(inPos5)) \
    ((float)(inSz5))((float)(inSo5))((float)(inIn5))((float)(inR5))((float)(inG5))((float)(inB5)) \
    ((float)(inRot5))((float)(inDs5))

#endif  /* MRD_FREELENS_DEVICE_H */
