/* Shared single-source GPU kernels of the depth estimation engine (mrd/depth.h,
** core/kernels/mrd_depth_device.h): consumed by every effect kernel file that
** estimates depth (MRD Depth Estimate, MRD Z Defocus's Estimated source).
** Include from inside a GF_DEVICE_TARGET_DEVICE block, after KernelCore.h /
** KernelMemory.h, mrd_flow_device.h and mrd_depth_device.h.
**
** The three flow kernels (MrdFlowDown / Coarse / Refine) are the same bodies as
** effects/retime/kernels/retime.kernel's (they run on the working-grid frames
** here); the flow engine's smoothing and field kernels are replaced by
** MrdDepthParSmooth (the same median + the block's validity) and the parallax
** kernels. Value structs: MrdDepthValues (MRD_DEPTH_VALUES) and MrdFlowValues
** (MRD_FLOW_VALUES) in core/kernels/mrd_kernel_values.h.
*/
#ifndef MRD_DEPTH_KERNELS_H
#define MRD_DEPTH_KERNELS_H

GF_KERNEL_FUNCTION(MrdDepthDown,
    ((GF_PTR_READ_ONLY(float4))(inFrame))
    ((GF_PTR(float4))(outF)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y < (unsigned int)inHc)
    {
        MrdDepthDownAt(inFrame, inP0, inFw, inFh, !!in16f, inWx, inWy, inLwI, inLhI, inCell, inWc, (int)inXY.x,
                       (int)inXY.y, outF, inP1);
    }
}

GF_KERNEL_FUNCTION(MrdDepthTemporal,
    ((GF_PTR_READ_ONLY(float4))(inFk))
    ((GF_PTR_READ_ONLY(float4))(inFc))
    ((GF_PTR(float4))(ioAcc)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y < (unsigned int)inHc)
    {
        MrdDepthTemporalAt(inFk, inP0, inFc, inP1, ioAcc, inP2, !!in16f, inWc, (int)inXY.x, (int)inXY.y, inWt, inIsCur,
                           inFirst, inLast, inTsigma);
    }
}

GF_KERNEL_FUNCTION(MrdDepthCue,
    ((GF_PTR_READ_ONLY(float4))(inS))
    ((GF_PTR(float4))(outCue)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y < (unsigned int)inHc)
    {
        MrdDepthCueAt(inS, inP0, !!in16f, inWc, inHc, (int)inXY.x, (int)inXY.y, outCue, inP1);
    }
}

GF_KERNEL_FUNCTION(MrdDepthSky,
    ((GF_PTR_READ_ONLY(float4))(inS))
    ((GF_PTR(float4))(outSky)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y == 0)
    {
        float4 o;
        o.x = MrdDepthSkyColumnAt(inS, inP0, !!in16f, inWc, inHc, (int)inXY.x);
        o.y = 0.0f;
        o.z = 0.0f;
        o.w = 0.0f;
        WriteFloat4(o, outSky, (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdDepthLumaRow,
    ((GF_PTR_READ_ONLY(float4))(inF))
    ((GF_PTR(float4))(outRows)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inHc && inXY.y == 0)
    {
        float4 o;
        o.x = MrdDepthLumaRowAt(inF, inP0, !!in16f, inWc, (int)inXY.x);
        o.y = 0.0f;
        o.z = 0.0f;
        o.w = 0.0f;
        WriteFloat4(o, outRows, (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdDepthGainStat,
    ((GF_PTR_READ_ONLY(float4))(inRows0))
    ((GF_PTR_READ_ONLY(float4))(inRows1))
    ((GF_PTR(float4))(outGain)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x == 0 && inXY.y == 0)
    {
        float4 o;
        o.x = MrdDepthGainRun(inRows0, inRows1, !!in16f, inHc);
        o.y = 0.0f;
        o.z = 0.0f;
        o.w = 0.0f;
        WriteFloat4(o, outGain, 0, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdDepthGainApply,
    ((GF_PTR_READ_ONLY(float4))(inF))
    ((GF_PTR_READ_ONLY(float4))(inGain))
    ((GF_PTR(float4))(outG)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y < (unsigned int)inHc)
    {
        float g = ReadFloat4(inGain, 0, !!in16f).x;
        float4 c = ReadFloat4(inF, (int)inXY.y * inP0 + (int)inXY.x, !!in16f);
        c.x = c.x * g;
        c.y = c.y * g;
        c.z = c.z * g;
        WriteFloat4(c, outG, (int)inXY.y * inP2 + (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdFlowDown,
    ((GF_PTR_READ_ONLY(float4))(inF0))
    ((GF_PTR_READ_ONLY(float4))(inF1))
    ((GF_PTR(float4))(outC0))
    ((GF_PTR(float4))(outC1)),
    MRD_FLOW_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inCw && inXY.y < (unsigned int)inCh)
    {
        float4 o0;
        o0.x = MrdFlowCoarseAt(inF0, inPitch0, inW0, inH0, !!in16f, inWx0, inWy0, (int)inXY.x, (int)inXY.y);
        o0.y = 0.0f;
        o0.z = 0.0f;
        o0.w = 0.0f;
        float4 o1;
        o1.x = MrdFlowCoarseAt(inF1, inPitch1, inW1, inH1, !!in16f, inWx1, inWy1, (int)inXY.x, (int)inXY.y);
        o1.y = 0.0f;
        o1.z = 0.0f;
        o1.w = 0.0f;
        WriteFloat4(o0, outC0, (int)inXY.y * inPitchC + (int)inXY.x, !!in16f);
        WriteFloat4(o1, outC1, (int)inXY.y * inPitchC + (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdFlowCoarse,
    ((GF_PTR_READ_ONLY(float4))(inC0))
    ((GF_PTR_READ_ONLY(float4))(inC1))
    ((GF_PTR(float4))(outV)),
    MRD_FLOW_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inNbx && inXY.y < (unsigned int)inNby)
    {
        float4 o = MrdFlowCoarseSearch(inC0, inC1, inPitchC, !!in16f, inCw, inCh, inBlock, inCr, (int)inXY.x,
                                       (int)inXY.y);
        WriteFloat4(o, outV, (int)inXY.y * inPitchV + (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdFlowRefine,
    ((GF_PTR_READ_ONLY(float4))(inF0))
    ((GF_PTR_READ_ONLY(float4))(inF1))
    ((GF_PTR_READ_ONLY(float4))(inVc))
    ((GF_PTR(float4))(outVf)),
    MRD_FLOW_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inNbx && inXY.y < (unsigned int)inNby)
    {
        float4 c = ReadFloat4(inVc, (int)inXY.y * inPitchV + (int)inXY.x, !!in16f);
        float4 o = MrdFlowRefineAt(inF0, inPitch0, inW0, inH0, inF1, inPitch1, inW1, inH1, !!in16f, inWx0, inWy0, inWx1,
                                   inWy1, inLwI, inLhI, inBlock, (int)c.x, (int)c.y, (int)inXY.x, (int)inXY.y);
        WriteFloat4(o, outVf, (int)inXY.y * inPitchV + (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdDepthParSmooth,
    ((GF_PTR_READ_ONLY(float4))(inVf))
    ((GF_PTR(float4))(outVs)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inNbx && inXY.y < (unsigned int)inNby)
    {
        float4 o = MrdDepthParSmoothAt(inVf, inP0, !!in16f, inNbx, inNby, (int)inXY.x, (int)inXY.y);
        WriteFloat4(o, outVs, (int)inXY.y * inP1 + (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdDepthParStats,
    ((GF_PTR_READ_ONLY(float4))(inVf))
    ((GF_PTR(float4))(outSt)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x == 0 && inXY.y == 0)
    {
        MrdDepthParStatsRun(inVf, inP0, !!in16f, inNbx, inNby, outSt, inP1);
    }
}

GF_KERNEL_FUNCTION(MrdDepthParCell,
    ((GF_PTR_READ_ONLY(float4))(inVs))
    ((GF_PTR_READ_ONLY(float4))(inSt))
    ((GF_PTR(float4))(ioCue)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y < (unsigned int)inHc)
    {
        MrdDepthParCellAt(inVs, inP0, inSt, ioCue, inP2, !!in16f, inWc, inNbx, inNby, (int)inXY.x, (int)inXY.y);
    }
}

GF_KERNEL_FUNCTION(MrdDepthRows,
    ((GF_PTR_READ_ONLY(float4))(inCue))
    ((GF_PTR(float4))(outRows)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inHc && inXY.y == 0)
    {
        MrdDepthRowAt(inCue, inP0, outRows, inP1, !!in16f, inWc, (int)inXY.x);
    }
}

GF_KERNEL_FUNCTION(MrdDepthGlobal,
    ((GF_PTR_READ_ONLY(float4))(inSky))
    ((GF_PTR_READ_ONLY(float4))(inRows))
    ((GF_PTR(float4))(outGlob)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x == 0 && inXY.y == 0)
    {
        MrdDepthGlobalRun(inSky, inP0, inRows, inP1, outGlob, !!in16f, inWc, inHc, inHorizon);
    }
}

GF_KERNEL_FUNCTION(MrdDepthFuse,
    ((GF_PTR_READ_ONLY(float4))(inCue))
    ((GF_PTR_READ_ONLY(float4))(inRows))
    ((GF_PTR_READ_ONLY(float4))(inGlob))
    ((GF_PTR(float4))(outNear)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y < (unsigned int)inHc)
    {
        float v = MrdDepthFuseAt(inCue, inP0, inRows, inP1, inGlob, !!in16f, inWc, inHc, (int)inXY.x, (int)inXY.y,
                                 inPrior, inAtmosphere, inSharpness, inParallax);
        float4 o;
        o.x = v;
        o.y = 0.0f;
        o.z = 0.0f;
        o.w = 0.0f;
        WriteFloat4(o, outNear, (int)inXY.y * inP3 + (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdDepthGuideH,
    ((GF_PTR_READ_ONLY(float4))(inF))
    ((GF_PTR_READ_ONLY(float4))(inNear))
    ((GF_PTR(float4))(outT)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y < (unsigned int)inHc)
    {
        float4 o = MrdDepthGuideHAt(inF, inP0, inNear, inP1, !!in16f, inWc, (int)inXY.x, (int)inXY.y, inGr);
        WriteFloat4(o, outT, (int)inXY.y * inP2 + (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdDepthGuideAB,
    ((GF_PTR_READ_ONLY(float4))(inT))
    ((GF_PTR(float4))(outAB)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inWc && inXY.y < (unsigned int)inHc)
    {
        float4 o = MrdDepthGuideABAt(inT, inP0, !!in16f, inWc, inHc, (int)inXY.x, (int)inXY.y, inGr, inEdge);
        WriteFloat4(o, outAB, (int)inXY.y * inP1 + (int)inXY.x, !!in16f);
    }
}

GF_KERNEL_FUNCTION(MrdDepthApply,
    ((GF_PTR_READ_ONLY(float4))(inAB))
    ((GF_PTR_READ_ONLY(float4))(inSrc))
    ((GF_PTR(float4))(outDst)),
    MRD_DEPTH_VALUES,
    ((uint2)(inXY)(KERNEL_XY)))
{
    if (inXY.x < (unsigned int)inDstW && inXY.y < (unsigned int)inDstH)
    {
        float4 o = MrdDepthPixelAt(inAB, inP0, inSrc, inP1, inSrcW, inSrcH, !!in16f, inWc, inHc, inCell, (int)inXY.x,
                                   (int)inXY.y, inOffX, inOffY, inLayerX0, inLayerY0, inShow, inNearIsWhite, inContrast,
                                   inGamma);
        WriteFloat4(o, outDst, (int)inXY.y * inP2 + (int)inXY.x, !!in16f);
    }
}

#endif  /* MRD_DEPTH_KERNELS_H */
