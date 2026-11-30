/* Shared single-source GPU support for ALL transition kernels: the matte
** curve, bounds-guarded two-input sampling, and the premultiplied
** exact-endpoint mix. Mirrors core/include/mrd/transition.h
** (TransitionMatte / SampleOr0 / Mix) — keep in sync; per-effect parity
** smokes catch drift. Include from inside a GF_DEVICE_TARGET_DEVICE block,
** after KernelCore.h/KernelMemory.h. GPU worlds are BGRA (.w = alpha).
*/
#ifndef MRD_TRANSITION_SUPPORT_H
#define MRD_TRANSITION_SUPPORT_H

#include "mrd_noise_device.h"

GF_DEVICE_FUNCTION float MrdTransitionMatte(float field, float progress, float softness,
                                            int invert)
{
    /* Endpoints exact for every field; invert flips the reveal order (field),
    ** never the transition direction (mirrors mrd::TransitionMatte). */
    if (progress <= 0.0f) return 0.0f;
    if (progress >= 1.0f) return 1.0f;
    if (invert) field = 1.0f - field;
    float pp = progress * (1.0f + softness) - softness;
    float m;
    if (softness < 1e-6f)
    {
        m = (field <= pp) ? 1.0f : 0.0f;
    }
    else
    {
        float u = (pp - (field - softness)) / softness;
        u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
        m = u * u * (3.0f - 2.0f * u);
    }
    return m;
}

/* Sample with bounds guard; outside (or when the input is absent) reads as
** transparent. The union result rect can exceed either input. */
GF_DEVICE_FUNCTION float4 MrdSampleOr0(GF_PTR_READ_ONLY(float4) img, int pitch,
                                       int w, int h, int x, int y, int has, bool is16f)
{
    int cx = min(max(x, 0), w - 1);
    int cy = min(max(y, 0), h - 1);
    float4 s = ReadFloat4(img, cy * pitch + cx, is16f);
    if (!has || x < 0 || y < 0 || x >= w || y >= h)
    {
        s.x = 0.0f; s.y = 0.0f; s.z = 0.0f; s.w = 0.0f;
    }
    return s;
}

/* Premultiplied crossfade with exact endpoints (pure A at 0, pure B at 1). */
GF_DEVICE_FUNCTION float4 MrdPremultMix(float4 a, float4 b, float m)
{
    if (m >= 1.0f)
    {
        return b;
    }
    if (m > 0.0f)
    {
        float pr = a.z * a.w + (b.z * b.w - a.z * a.w) * m;
        float pg = a.y * a.w + (b.y * b.w - a.y * a.w) * m;
        float pb = a.x * a.w + (b.x * b.w - a.x * a.w) * m;
        float oa = a.w + (b.w - a.w) * m;
        float inv = oa > 1e-6f ? 1.0f / oa : 0.0f;
        a.z = pr * inv;
        a.y = pg * inv;
        a.x = pb * inv;
        a.w = oa;
    }
    return a;
}

/* ---- The wipe edge: mirrors mrd::WipeTimingField / WipeEdgeDist / WipeEdgeEnvelope / WipeEdgeComposite
** (core/include/mrd/transition.h) — keep in sync. Every default leaves a wipe as it was. */
GF_DEVICE_FUNCTION float MrdWipeTimingField(float f, float px, float py, float gAdd, float gDx, float gDy,
                                            float gMin, float gInv)
{
    if (gAdd <= 0.0f) return f;
    float r = (px * gDx + py * gDy - gMin) * gInv;
    r = r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r);
    return (f + gAdd * r) / (1.0f + gAdd);
}

GF_DEVICE_FUNCTION float MrdWipeEdgeDist(float field, float progress, float softness)
{
    float pp = progress * (1.0f + softness) - softness;
    return field - (pp + 0.5f * softness);
}

GF_DEVICE_FUNCTION float MrdWipeEdgeEnvelope(float progress, float softness, float reach)
{
    float r = reach / (1.0f + softness);
    r = r < 1e-6f ? 1e-6f : (r > 0.5f ? 0.5f : r);
    float a = progress / r;
    float b = (1.0f - progress) / r;
    a = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
    b = b < 0.0f ? 0.0f : (b > 1.0f ? 1.0f : b);
    return a * a * (3.0f - 2.0f * a) * (b * b * (3.0f - 2.0f * b));
}

/* c is BGRA (.z = red, .x = blue, .w = alpha). */
GF_DEVICE_FUNCTION float4 MrdWipeEdgeComposite(float4 c, float d, float px, float py,
    float bHalf, float bSoft, float bShift, float bOp, float bR, float bG, float bB,
    float glR, float glG, float glB, float glIR, float glIG, float glIB,
    float nAmp, float nCell, float nPhase, float fade)
{
    float t = fabs(d - bShift);
    float ba = 0.0f;
    if (bOp > 0.0f && bHalf > 0.0f)
    {
        if (bSoft > 1e-6f)
        {
            float u = (bHalf + 0.5f * bSoft - t) / bSoft;
            u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
            ba = u * u * (3.0f - 2.0f * u);
        }
        else
        {
            ba = t <= bHalf ? 1.0f : 0.0f;
        }
        ba *= bOp * fade;
    }
    float gr = 0.0f, gg = 0.0f, gb = 0.0f;
    if (glR > 0.0f || glG > 0.0f || glB > 0.0f)
    {
        float tg = t > bHalf ? t - bHalf : 0.0f;
        float k = 1.0f;
        if (nAmp > 0.0f)
        {
            float fl = floor(nPhase);
            unsigned int s0 = (unsigned int)(int)fl + 0x6D2B79F5u;
            float fr = nPhase - fl;
            fr = fr * fr * (3.0f - 2.0f * fr);
            float n0 = MrdValueNoise01(px, py, nCell, s0);
            float n1 = MrdValueNoise01(px, py, nCell, s0 + 1u);
            float n = n0 + (n1 - n0) * fr;
            k = 1.0f + nAmp * (2.0f * n - 1.0f);
            k = k < 0.0f ? 0.0f : k;
        }
        float qr = tg * glIR;
        float qg = tg * glIG;
        float qb = tg * glIB;
        gr = glR * k * fade * exp(-qr * qr);
        gg = glG * k * fade * exp(-qg * qg);
        gb = glB * k * fade * exp(-qb * qb);
    }
    float pr = c.z * c.w;
    float pg = c.y * c.w;
    float pb = c.x * c.w;
    float pa = c.w;
    pr += gr;
    pg += gg;
    pb += gb;
    float gm = gr > gg ? gr : gg;
    gm = gm > gb ? gm : gb;
    pa = pa + (1.0f - pa) * (gm < 1.0f ? gm : 1.0f);
    pr = pr * (1.0f - ba) + bR * ba;
    pg = pg * (1.0f - ba) + bG * ba;
    pb = pb * (1.0f - ba) + bB * ba;
    pa = pa * (1.0f - ba) + ba;
    float inv = pa > 1e-6f ? 1.0f / pa : 0.0f;
    float4 o;
    o.z = pr * inv;
    o.y = pg * inv;
    o.x = pb * inv;
    o.w = pa;
    return o;
}

/* Standard wipe-kernel value prefix — MUST stay in exact sync with
** MrdWipeValuesPrefix (mrd_kernel_values.h). Kernels append shape extras
** after this sequence (Boost.PP sequences concatenate by juxtaposition). */
/* The wipe edge's values (border band, glow, timing gradient, direction) — MUST stay in exact sync with
** MrdWipeEdgeValues (mrd_kernel_values.h). Ends MRD_WIPE_VALUES_PREFIX, and the circle / line wipes' own lists. */
#define MRD_WIPE_EDGE_VALUES \
    ((int)(inEdgeActive))((int)(inEdgeSwap))((float)(inEdgeReach)) \
    ((float)(inGradAdd))((float)(inGradDx))((float)(inGradDy))((float)(inGradMin))((float)(inGradInvRange)) \
    ((float)(inBorderHalf))((float)(inBorderSoft))((float)(inBorderShift))((float)(inBorderOpacity)) \
    ((float)(inBorderR))((float)(inBorderG))((float)(inBorderB)) \
    ((float)(inGlowR))((float)(inGlowG))((float)(inGlowB)) \
    ((float)(inGlowInvWR))((float)(inGlowInvWG))((float)(inGlowInvWB)) \
    ((float)(inNoiseAmp))((float)(inNoiseCell))((float)(inNoisePhase))

/* The same values as a CUDA wrapper's parameter list and call arguments (the wrappers are not built yet: INF-08). */
#define MRD_WIPE_EDGE_CUDA_PARAMS \
    int eAct, int eSwap, float eReach, float gAdd, float gDx, float gDy, float gMin, float gInv, \
    float bHalf, float bSoft, float bShift, float bOp, float bR, float bG, float bB, \
    float glR, float glG, float glB, float glIR, float glIG, float glIB, float nAmp, float nCell, float nPhase
#define MRD_WIPE_EDGE_CUDA_ARGS \
    eAct, eSwap, eReach, gAdd, gDx, gDy, gMin, gInv, bHalf, bSoft, bShift, bOp, bR, bG, bB, \
    glR, glG, glB, glIR, glIG, glIB, nAmp, nCell, nPhase

#define MRD_WIPE_VALUES_PREFIX \
    ((int)(inAPitch))((int)(inBPitch))((int)(inDstPitch))((int)(in16f)) \
    ((int)(inDstW))((int)(inDstH))((int)(inAW))((int)(inAH))((int)(inBW))((int)(inBH)) \
    ((int)(inOffAX))((int)(inOffAY))((int)(inOffBX))((int)(inOffBY))((int)(inHasB)) \
    ((float)(inLayerX0))((float)(inLayerY0)) \
    ((float)(inProgress))((float)(inSoftness))((int)(inInvert)) \
    MRD_WIPE_EDGE_VALUES

/* Shared tail of every wipe kernel body: RAW field -> Invert (reveal order) -> clamped field -> timing gradient ->
** matte (MrdTransitionMatte, always the classic travel) -> sample A/B -> direction -> premult mix -> edge band / glow
** from the unclamped field, scaled by the progress envelope and faded where the band's field sits apart from the
** matte's by more than their reach (never at progress 0 or 1, which stay exact A / B). Mirrors mrd::WipeShade. Needs
** the MRD_WIPE_VALUES_PREFIX names (or a list with the same names ending in MRD_WIPE_EDGE_VALUES). */
#define MRD_WIPE_APPLY(fieldExpr) \
    do { \
        float mrdR_ = (fieldExpr); \
        if (inInvert) mrdR_ = 1.0f - mrdR_; \
        float mrdC_ = mrdR_ < 0.0f ? 0.0f : (mrdR_ > 1.0f ? 1.0f : mrdR_); \
        float mrdPx_ = inLayerX0 + (float)inXY.x + 0.5f; \
        float mrdPy_ = inLayerY0 + (float)inXY.y + 0.5f; \
        float mrdF_ = MrdWipeTimingField(mrdC_, mrdPx_, mrdPy_, inGradAdd, inGradDx, inGradDy, inGradMin, \
                                         inGradInvRange); \
        float mrdM_ = MrdTransitionMatte(mrdF_, inProgress, inSoftness, 0); \
        float4 mrdA_ = MrdSampleOr0(inA, inAPitch, inAW, inAH, \
                                    (int)inXY.x + inOffAX, (int)inXY.y + inOffAY, 1, !!in16f); \
        float4 mrdB_ = MrdSampleOr0(inB, inBPitch, inBW, inBH, \
                                    (int)inXY.x + inOffBX, (int)inXY.y + inOffBY, inHasB, !!in16f); \
        if (inEdgeSwap) { float4 mrdT_ = mrdA_; mrdA_ = mrdB_; mrdB_ = mrdT_; } \
        float4 mrdO_ = MrdPremultMix(mrdA_, mrdB_, mrdM_); \
        if (inEdgeActive && inProgress > 0.0f && inProgress < 1.0f) \
        { \
            float mrdReach_ = inEdgeReach > 1e-6f ? inEdgeReach : 1e-6f; \
            float mrdFade_ = MrdWipeEdgeEnvelope(inProgress, inSoftness, inEdgeReach); \
            float mrdOv_ = fabs(mrdR_ - mrdC_) / (1.0f + inGradAdd); \
            if (mrdOv_ > 0.0f) \
            { \
                float mrdF2_ = 1.0f - mrdOv_ / mrdReach_; \
                mrdFade_ *= mrdF2_ < 0.0f ? 0.0f : mrdF2_; \
            } \
            if (mrdFade_ > 0.0f) \
            { \
                float mrdFr_ = MrdWipeTimingField(mrdR_, mrdPx_, mrdPy_, inGradAdd, inGradDx, inGradDy, inGradMin, \
                                                  inGradInvRange); \
                mrdO_ = MrdWipeEdgeComposite(mrdO_, MrdWipeEdgeDist(mrdFr_, inProgress, inSoftness), mrdPx_, mrdPy_, \
                    inBorderHalf, inBorderSoft, inBorderShift, inBorderOpacity, inBorderR, inBorderG, inBorderB, \
                    inGlowR, inGlowG, inGlowB, inGlowInvWR, inGlowInvWG, inGlowInvWB, \
                    inNoiseAmp, inNoiseCell, inNoisePhase, mrdFade_); \
            } \
        } \
        WriteFloat4(mrdO_, outDst, (int)inXY.y * inDstPitch + (int)inXY.x, !!in16f); \
    } while (0)

#endif  /* MRD_TRANSITION_SUPPORT_H */
