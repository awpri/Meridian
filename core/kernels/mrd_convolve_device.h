/* Shared GPU mirror of the kernel-layer convolution (mrd/convolve.h,
** core/src/convolve.cpp): the weight of one kernel-grid cell. The
** MrdConvolvePrep / MrdConvolve kernel bodies live in the effect's .kernel
** (same order as ConvolveWeights / ConvolveRender). Needs mrd_warp_device.h
** (MrdWarpSample). BGRA: .x b .y g .z r .w a. */
#ifndef MRD_CONVOLVE_DEVICE_H
#define MRD_CONVOLVE_DEVICE_H

GF_DEVICE_FUNCTION float MrdConvWeight(float4 c, int kind, int invert)
{
    float l = 0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x;
    float wv = kind == 1 ? c.w : (kind == 2 ? l : l * c.w);
    if (invert != 0) wv = 1.0f - wv;
    return wv > 0.0f ? wv : 0.0f;
}

#define MRD_CONVOLVE_VALUES \
    ((int)(inAPitch))((int)(inKPitch))((int)(inWPitch))((int)(inDstPitch))((int)(in16f)) \
    ((int)(inAW))((int)(inAH))((int)(inKW))((int)(inKH))((int)(inDstW))((int)(inDstH)) \
    ((int)(inOffX))((int)(inOffY))((int)(inHasK))((int)(inR))((int)(inKind))((int)(inInvert)) \
    ((float)(inGamma))((float)(inGain))((float)(inMix))

#endif  /* MRD_CONVOLVE_DEVICE_H */
