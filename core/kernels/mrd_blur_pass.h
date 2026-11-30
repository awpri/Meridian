/* Shared single-source GPU kernel: one separable blur pass (MrdBlurPass).
** Consumed by any effect kernel file that needs a blur stage (blur_gauss,
** sharpen, later glow/soft-focus/...). Include from inside a
** GF_DEVICE_TARGET_DEVICE block, after KernelCore.h/KernelMemory.h.
**
** Mirrors mrd::BlurWeight / mrd::BlurRender / CoverageWindow
** (core/src/blur.cpp) tap-for-tap. Change both together; the per-effect
** parity smoke tests catch drift.
**
** Value-argument order is pinned by MrdBlurPassValues in
** core/kernels/mrd_kernel_values.h — keep all three in sync.
*/
#ifndef MRD_BLUR_PASS_KERNEL_H
#define MRD_BLUR_PASS_KERNEL_H

#if GF_DEVICE_TARGET_HLSL
    #ifndef fmax
        #define fmax max
    #endif
    #ifndef fmin
        #define fmin min
    #endif
#endif

GF_KERNEL_FUNCTION(MrdBlurPass,
    ((GF_PTR_READ_ONLY(float4))(inSrc))
    ((GF_PTR(float4))(outDst)),
    ((int)(inSrcPitch))
    ((int)(inDstPitch))
    ((int)(in16f))
    ((int)(inSrcW))
    ((int)(inSrcH))
    ((int)(inDstW))
    ((int)(inDstH))
    ((int)(inOffX))
    ((int)(inOffY))
    ((int)(inHoriz))
    ((int)(inRadius))
    ((int)(inFilter))
    ((int)(inEdge))
    ((float)(inWidth))
    ((int)(inCovOff))
    ((int)(inCovExtent)),
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inDstW && inXY.y < (unsigned int)inDstH)
    {
        int dx = inHoriz ? 1 : 0;
        int dy = inHoriz ? 0 : 1;
        float sigma = fmax(inWidth * 0.5f, 1e-3f);

        float accX = 0.0f, accY = 0.0f, accZ = 0.0f, accW = 0.0f, wsum = 0.0f;
        float cov = 0.0f;   /* blurred inside-indicator along this axis (Repeat window) */
        int covPos = inHoriz ? (int)inXY.x : (int)inXY.y;

        for (int k = -inRadius; k <= inRadius; ++k)
        {
            float ak = (float)(k < 0 ? -k : k);
            float w;
            if (inFilter == 1)          /* Gauss */
            {
                float t = ak / sigma;
                w = exp(-0.5f * t * t);
            }
            else if (inFilter == 2)     /* Triangle */
            {
                w = fmax(0.0f, 1.0f - ak / (0.5f * inWidth + 1.0f));
            }
            else                        /* Box, fractional edges */
            {
                w = fmin(fmax(0.5f * inWidth - ak + 1.0f, 0.0f), 1.0f);
            }

            int sx = (int)inXY.x + inOffX + k * dx;
            int sy = (int)inXY.y + inOffY + k * dy;
            int inside = (sx >= 0 && sy >= 0 && sx < inSrcW && sy < inSrcH) ? 1 : 0;
            /* Edge policy (mirrors mrd::SampleEdge + CoverageWindow):
            **   1 Repeat      = clamp taps fully; alpha windowed after the loop
            **   2 Transparent = outside taps add zero
            **   3 HoldFrame   = clamp taps fully inside the footprint; output
            **     pixels whose center maps OUTSIDE the original source extent
            **     are zeroed after the loop (a held frame ends at its edge)   */
            if (inside || inEdge != 2)
            {
                if (!inside)
                {
                    sx = min(max(sx, 0), inSrcW - 1);
                    sy = min(max(sy, 0), inSrcH - 1);
                }
                float4 s = ReadFloat4(inSrc, sy * inSrcPitch + sx, !!in16f);
                accX += s.x * w;
                accY += s.y * w;
                accZ += s.z * w;
                accW += s.w * w;
            }
            /* Coverage counts ORIGINAL source extent along this axis (the V pass
            ** samples the intermediate but must window against real source rows). */
            int covIdx = covPos + inCovOff + k;
            if (covIdx >= 0 && covIdx < inCovExtent)
            {
                cov += w;
            }
            wsum += w;                  /* normalize over ALL taps (matches CPU) */
        }

        /* No portable float4 constructor in KernelSupport: read a guaranteed
        ** in-bounds pixel and overwrite every component. */
        int cx = min(max((int)inXY.x + inOffX, 0), inSrcW - 1);
        int cy = min(max((int)inXY.y + inOffY, 0), inSrcH - 1);
        float4 o = ReadFloat4(inSrc, cy * inSrcPitch + cx, !!in16f);
        o.x = accX / wsum;
        o.y = accY / wsum;
        o.z = accZ / wsum;
        o.w = accW / wsum;
        if (inEdge == 1)    /* Repeat: 1 inside/on the border, 1->0 across the radius */
        {
            float window = 2.0f * cov / wsum;
            o.w *= fmin(window, 1.0f);
        }
        else if (inEdge == 3)   /* HoldFrame: transparent beyond the footprint */
        {
            int c0 = covPos + inCovOff;
            if (c0 < 0 || c0 >= inCovExtent)
            {
                o.x = 0.0f; o.y = 0.0f; o.z = 0.0f; o.w = 0.0f;
            }
        }
        WriteFloat4(o, outDst, (int)inXY.y * inDstPitch + (int)inXY.x, !!in16f);
    }
}

#endif  /* MRD_BLUR_PASS_KERNEL_H */
