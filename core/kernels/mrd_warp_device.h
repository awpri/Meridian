/* Shared single-source GPU warp engine: tap-for-tap mirror of mrd/warp.h
** (WarpTap / WarpSample / WarpSsOffset / WarpBody). Keep in sync. Include
** from inside a GF_DEVICE_TARGET_DEVICE block after KernelCore/KernelMemory.
** GPU worlds are BGRA (.x blue, .y green, .z red, .w alpha).
**
** A warp kernel declares its map as a device function returning float2 and
** runs MRD_WARP_APPLY(expr) where expr is an expression of mrdLx_/mrdLy_
** (the layer point) yielding the float2 source layer point. */
#ifndef MRD_WARP_DEVICE_H
#define MRD_WARP_DEVICE_H

/* Edge: 1 Transparent, 2 Repeat, 3 Mirror, 4 Hold. -1 = transparent tap. */
GF_DEVICE_FUNCTION int MrdWarpTap(int i, int n, int edge)
{
    if (i >= 0 && i < n) return i;
    if (edge == 2)
    {
        int m = i % n;
        return m < 0 ? m + n : m;
    }
    if (edge == 3)
    {
        int p = 2 * n;
        int m = i % p;
        if (m < 0) m += p;
        return m < n ? m : p - 1 - m;
    }
    if (edge == 4)
    {
        return i < 0 ? 0 : n - 1;
    }
    return -1;
}

/* Premultiplied bilinear at source-local continuous coords (centers at +0.5);
** exact pixel centers return the pixel bit-exactly. */
GF_DEVICE_FUNCTION float4 MrdWarpSample(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h,
                                        float sx, float sy, int edge, bool is16f)
{
    float4 zero;
    zero.x = 0.0f; zero.y = 0.0f; zero.z = 0.0f; zero.w = 0.0f;
    if (sx >= 1.0e29f) return zero;  /* map sentinel: transparent (mrd::kWarpOutside) */
    float fx = sx - 0.5f;
    float fy = sy - 0.5f;
    float x0f = floor(fx);
    float y0f = floor(fy);
    float tx = fx - x0f;
    float ty = fy - y0f;
    int x0 = (int)x0f;
    int y0 = (int)y0f;
    if (tx == 0.0f && ty == 0.0f)
    {
        int ix = MrdWarpTap(x0, w, edge);
        int iy = MrdWarpTap(y0, h, edge);
        if (ix < 0 || iy < 0) return zero;
        return ReadFloat4(img, iy * pitch + ix, is16f);
    }
    int ix0 = MrdWarpTap(x0, w, edge);
    int ix1 = MrdWarpTap(x0 + 1, w, edge);
    int iy0 = MrdWarpTap(y0, h, edge);
    int iy1 = MrdWarpTap(y0 + 1, h, edge);
    float pr = 0.0f;
    float pg = 0.0f;
    float pb = 0.0f;
    float pa = 0.0f;
    for (int j = 0; j < 2; ++j)
    {
        int iy = j == 0 ? iy0 : iy1;
        float wy = j == 0 ? 1.0f - ty : ty;
        for (int i = 0; i < 2; ++i)
        {
            int ix = i == 0 ? ix0 : ix1;
            if (ix < 0 || iy < 0) continue;
            float wx = i == 0 ? 1.0f - tx : tx;
            float4 c = ReadFloat4(img, iy * pitch + ix, is16f);
            float wgt = wx * wy;
            float wa = wgt * c.w;
            pr += c.z * wa;
            pg += c.y * wa;
            pb += c.x * wa;
            pa += wa;
        }
    }
    if (pa <= 1e-9f) return zero;
    float inv = 1.0f / pa;
    float4 o;
    o.x = pb * inv; o.y = pg * inv; o.z = pr * inv; o.w = pa;
    return o;
}

GF_DEVICE_FUNCTION float MrdWarpSsOffset(int k, int yAxis)
{
    int bit = yAxis ? (k >> 1) : (k & 1);
    return bit != 0 ? 0.25f : -0.25f;
}

/* Standard warp value prefix — MUST match MrdWarpValuesPrefix. */
#define MRD_WARP_VALUES_PREFIX \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f)) \
    ((int)(inSrcW))((int)(inSrcH))((int)(inDstW))((int)(inDstH)) \
    ((float)(inLayerX0))((float)(inLayerY0))((float)(inSrcX0))((float)(inSrcY0)) \
    ((int)(inEdge))((int)(inSs))

/* Engine loop body for one output pixel (mirrors mrd::WarpBody). MAP_EXPR is
** a float2-valued expression of mrdLx_, mrdLy_. */
#define MRD_WARP_APPLY(MAP_EXPR) \
    do { \
        int mrdN_ = inSs > 1 ? 4 : 1; \
        float4 mrdOut_; \
        if (mrdN_ == 1) \
        { \
            float mrdLx_ = inLayerX0 + (float)inXY.x + 0.5f; \
            float mrdLy_ = inLayerY0 + (float)inXY.y + 0.5f; \
            float2 mrdS_ = (MAP_EXPR); \
            mrdOut_ = MrdWarpSample(inSrc, inSrcPitch, inSrcW, inSrcH, mrdS_.x - inSrcX0, \
                                    mrdS_.y - inSrcY0, inEdge, !!in16f); \
        } \
        else \
        { \
            float mrdPr_ = 0.0f; \
            float mrdPg_ = 0.0f; \
            float mrdPb_ = 0.0f; \
            float mrdPa_ = 0.0f; \
            for (int mrdK_ = 0; mrdK_ < 4; ++mrdK_) \
            { \
                float mrdLx_ = inLayerX0 + (float)inXY.x + 0.5f + MrdWarpSsOffset(mrdK_, 0); \
                float mrdLy_ = inLayerY0 + (float)inXY.y + 0.5f + MrdWarpSsOffset(mrdK_, 1); \
                float2 mrdS_ = (MAP_EXPR); \
                float4 mrdC_ = MrdWarpSample(inSrc, inSrcPitch, inSrcW, inSrcH, \
                                             mrdS_.x - inSrcX0, mrdS_.y - inSrcY0, inEdge, \
                                             !!in16f); \
                mrdPr_ += mrdC_.z * mrdC_.w; \
                mrdPg_ += mrdC_.y * mrdC_.w; \
                mrdPb_ += mrdC_.x * mrdC_.w; \
                mrdPa_ += mrdC_.w; \
            } \
            float mrdA_ = mrdPa_ * 0.25f; \
            float mrdInv_ = mrdA_ > 1e-9f ? 1.0f / mrdPa_ : 0.0f; \
            mrdOut_.x = mrdPb_ * mrdInv_; \
            mrdOut_.y = mrdPg_ * mrdInv_; \
            mrdOut_.z = mrdPr_ * mrdInv_; \
            mrdOut_.w = mrdA_; \
        } \
        WriteFloat4(mrdOut_, outDst, (int)inXY.y * inDstPitch + (int)inXY.x, !!in16f); \
    } while (0)

#endif  /* MRD_WARP_DEVICE_H */
