/* Shared single-source GPU kernel: the dissolve-through-X mix (MrdThroughMix).
** A byte-identical copy of effects/through_glow's proven kernel (mirrors
** MrdDissolve / mrd::DissolveRender; value order pinned by MrdDissolveValues).
** Include from inside a GF_DEVICE_TARGET_DEVICE block. Used by the generic
** through-X wrapper (aegl/through_effect.h). */
#ifndef MRD_THROUGH_MIX_H
#define MRD_THROUGH_MIX_H

GF_KERNEL_FUNCTION(MrdThroughMix,
    ((GF_PTR_READ_ONLY(float4))(inA))
    ((GF_PTR_READ_ONLY(float4))(inB))
    ((GF_PTR(float4))(outDst)),
    ((int)(inAPitch))
    ((int)(inBPitch))
    ((int)(inDstPitch))
    ((int)(in16f))
    ((int)(inDstW))
    ((int)(inDstH))
    ((int)(inAW))
    ((int)(inAH))
    ((int)(inBW))
    ((int)(inBH))
    ((int)(inOffAX))
    ((int)(inOffAY))
    ((int)(inOffBX))
    ((int)(inOffBY))
    ((int)(inHasB))
    ((float)(inMix)),
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inDstW && inXY.y < (unsigned int)inDstH)
    {
        int ax = (int)inXY.x + inOffAX;
        int ay = (int)inXY.y + inOffAY;
        int bx = (int)inXY.x + inOffBX;
        int by = (int)inXY.y + inOffBY;

        int ca = min(max(ax, 0), inAW - 1);
        int cay = min(max(ay, 0), inAH - 1);
        float4 a = ReadFloat4(inA, cay * inAPitch + ca, !!in16f);
        if (ax < 0 || ay < 0 || ax >= inAW || ay >= inAH)
        {
            a.x = 0.0f; a.y = 0.0f; a.z = 0.0f; a.w = 0.0f;
        }

        int cb = min(max(bx, 0), inBW - 1);
        int cby = min(max(by, 0), inBH - 1);
        float4 b = ReadFloat4(inB, cby * inBPitch + cb, !!in16f);
        if (!inHasB || bx < 0 || by < 0 || bx >= inBW || by >= inBH)
        {
            b.x = 0.0f; b.y = 0.0f; b.z = 0.0f; b.w = 0.0f;
        }

        if (inMix >= 1.0f)
        {
            a = b;
        }
        else if (inMix > 0.0f)
        {
            float pr = a.z * a.w + (b.z * b.w - a.z * a.w) * inMix;
            float pg = a.y * a.w + (b.y * b.w - a.y * a.w) * inMix;
            float pb = a.x * a.w + (b.x * b.w - a.x * a.w) * inMix;
            float oa = a.w + (b.w - a.w) * inMix;
            float inv = oa > 1e-6f ? 1.0f / oa : 0.0f;
            a.z = pr * inv;
            a.y = pg * inv;
            a.x = pb * inv;
            a.w = oa;
        }
        WriteFloat4(a, outDst, (int)inXY.y * inDstPitch + (int)inXY.x, !!in16f);
    }
}

#endif  /* MRD_THROUGH_MIX_H */
