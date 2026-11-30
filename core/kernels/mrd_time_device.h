/* Shared GPU mirror of the time engine (mrd/timeops.h, core/src/timeops.cpp):
** the Init / Step / Final stages of TimePixel, one kernel each (bodies in the
** effect's .kernel); Step runs once per frame with ping-pong accumulators
** (aegl/time_effect.h). Accumulators are dst-sized float4 worlds holding the
** premultiplied fold in BGRA order (.z r .y g .x b .w a; diff keeps its
** running max in .z). Needs mrd_warp_device.h (MrdWarpSample). */
#ifndef MRD_TIME_DEVICE_H
#define MRD_TIME_DEVICE_H

GF_DEVICE_FUNCTION float MrdTLuma(float4 c) { return 0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x; }

GF_DEVICE_FUNCTION float4 MrdTPremul(float4 c, float w0, float w1, float w2, float w3, float k)
{
    float4 o;
    o.z = c.z * c.w * w0 * k;
    o.y = c.y * c.w * w1 * k;
    o.x = c.x * c.w * w2 * k;
    o.w = c.w * w3 * k;
    return o;
}

GF_DEVICE_FUNCTION float MrdTHat(float s, float sel)
{
    float d = s - sel;
    float h = 1.0f - (d < 0.0f ? -d : d);
    return h > 0.0f ? h : 0.0f;
}

/* Selector s(x): mode 1 = map luma at dst (x, y) (map world `img`), 2 = row. */
GF_DEVICE_FUNCTION float MrdTSelect(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int hasMap, bool is16f,
                                    int x, int y, int offX, int offY, int mode, float scale, float bias, float ly,
                                    float lh)
{
    if (mode == 1)
    {
        int mx = x + offX;
        int my = y + offY;
        float l = 0.0f;
        if (hasMap != 0 && mx >= 0 && my >= 0 && mx < w && my < h) l = MrdTLuma(ReadFloat4(img, my * pitch + mx, is16f));
        return bias + scale * l;
    }
    return bias + scale * (ly / lh);
}

GF_DEVICE_FUNCTION float4 MrdTFrame(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int hasFrame, bool is16f,
                                    int affine, float m0, float m1, float m2, float m3, float m4, float m5,
                                    float worldX0, float worldY0, int offX, int offY, float lx, float ly, int x, int y)
{
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    if (hasFrame == 0) return z;
    if (affine == 0)
    {
        int fx = x + offX;
        int fy = y + offY;
        if (fx < 0 || fy < 0 || fx >= w || fy >= h) return z;
        return ReadFloat4(img, fy * pitch + fx, is16f);
    }
    float sx = m0 * lx + m1 * ly + m2;
    float sy = m3 * lx + m4 * ly + m5;
    return MrdWarpSample(img, pitch, w, h, sx - worldX0, sy - worldY0, 1, is16f);
}

/* The map's luma at (mx, my), clamped to the map (Hold); 0 without a map. */
GF_DEVICE_FUNCTION float MrdTMapLuma(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int has, bool is16f, int mx,
                                     int my)
{
    if (has == 0 || w <= 0) return 0.0f;
    mx = mx < 0 ? 0 : (mx >= w ? w - 1 : mx);
    my = my < 0 ? 0 : (my >= h ? h - 1 : my);
    return MrdTLuma(ReadFloat4(img, my * pitch + mx, is16f));
}

/* mrd::TFrame with the feedback distortions (TimeFrame::lens / bub): the lens
** gradient (gx, gy) of the map at the pixel, then the bubble bubN times.
** Used by MRD Feedback Bubble / Feedback Distort; the other effects keep MrdTFrame. */
GF_DEVICE_FUNCTION float4 MrdTFrameD(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int hasFrame, bool is16f,
                                     int affine, float m0, float m1, float m2, float m3, float m4, float m5,
                                     float worldX0, float worldY0, int offX, int offY, float lx, float ly, int x, int y,
                                     float lens, float gx, float gy, float bub, int bubN, float bcx, float bcy,
                                     float brad)
{
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    if (hasFrame == 0) return z;
    if (affine == 0)
    {
        int fx = x + offX;
        int fy = y + offY;
        if (fx < 0 || fy < 0 || fx >= w || fy >= h) return z;
        return ReadFloat4(img, fy * pitch + fx, is16f);
    }
    float sx = m0 * lx + m1 * ly + m2;
    float sy = m3 * lx + m4 * ly + m5;
    sx = sx + lens * gx;
    sy = sy + lens * gy;
    if (bubN > 0 && bub != 0.0f)
    {
        float ir2 = 1.0f / (brad * brad);
        for (int i = 0; i < bubN; ++i)
        {
            float dx = sx - bcx;
            float dy = sy - bcy;
            float u = 1.0f - (dx * dx + dy * dy) * ir2;
            if (u > 0.0f)
            {
                float g = 1.0f - bub * u * u;
                sx = bcx + dx * g;
                sy = bcy + dy * g;
            }
        }
    }
    return MrdWarpSample(img, pitch, w, h, sx - worldX0, sy - worldY0, 1, is16f);
}

/* TimeGain (deflicker): one cell's premultiplied mean of `img` whose (0,0)
** sits at layer (wx0, wy0) — mirrors mrd::TimeCellMean. */
GF_DEVICE_FUNCTION float4 MrdTimeCellMean(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int has, bool is16f,
                                          float wx0, float wy0, int i, int j, int gx, int gy, float lw, float lh,
                                          GF_PTR_READ_ONLY(float4) mat, int mPitch, int mW, int mH, int mMode,
                                          float mx0, float my0)
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float al = 0.0f;
    if (has != 0)
    {
        float cw = lw / (float)gx;
        float ch = lh / (float)gy;
        for (int sy = 0; sy < 8; ++sy)
        {
            float py = ((float)j + ((float)sy + 0.5f) * 0.125f) * ch;
            int ty = (int)floor(py - wy0);
            for (int sx = 0; sx < 8; ++sx)
            {
                float px = ((float)i + ((float)sx + 0.5f) * 0.125f) * cw;
                int tx = (int)floor(px - wx0);
                if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
                float4 c = ReadFloat4(img, ty * pitch + tx, is16f);
                float wm = 1.0f;
                if (mMode != 0)
                {
                    int mtx = (int)floor(px - mx0);
                    int mty = (int)floor(py - my0);
                    float4 m;
                    m.x = 0.0f; m.y = 0.0f; m.z = 0.0f; m.w = 0.0f;
                    if (mtx >= 0 && mty >= 0 && mtx < mW && mty < mH) m = ReadFloat4(mat, mty * mPitch + mtx, is16f);
                    wm = mMode == 2 ? m.w : (0.2126f * m.z + 0.7152f * m.y + 0.0722f * m.x) * m.w;
                    wm = wm < 0.0f ? 0.0f : (wm > 1.0f ? 1.0f : wm);
                }
                r += wm * c.z * c.w;
                g += wm * c.y * c.w;
                b += wm * c.x * c.w;
                al += wm * c.w;
            }
        }
    }
    float k = 1.0f / 64.0f;
    float4 o;
    o.z = r * k; o.y = g * k; o.x = b * k; o.w = al * k;
    return o;
}

/* Bilinear between cell centers of a gx x gy grid world, each cell x `norm`
** first (mirrors TGridAt on the normalized CPU grid). */
GF_DEVICE_FUNCTION float4 MrdTimeGridAt(GF_PTR_READ_ONLY(float4) grid, int pitch, int gx, int gy, float lw, float lh,
                                        float norm, bool is16f, float lx, float ly)
{
    float u = lx / (lw / (float)gx) - 0.5f;
    float v = ly / (lh / (float)gy) - 0.5f;
    float uf = floor(u);
    float vf = floor(v);
    float fu = u - uf;
    float fv = v - vf;
    int i0 = (int)uf;
    int j0 = (int)vf;
    int i1 = i0 + 1;
    int j1 = j0 + 1;
    i0 = i0 < 0 ? 0 : (i0 > gx - 1 ? gx - 1 : i0);
    i1 = i1 < 0 ? 0 : (i1 > gx - 1 ? gx - 1 : i1);
    j0 = j0 < 0 ? 0 : (j0 > gy - 1 ? gy - 1 : j0);
    j1 = j1 < 0 ? 0 : (j1 > gy - 1 ? gy - 1 : j1);
    fu = fu < 0.0f ? 0.0f : (fu > 1.0f ? 1.0f : fu);
    fv = fv < 0.0f ? 0.0f : (fv > 1.0f ? 1.0f : fv);
    float4 c00 = ReadFloat4(grid, j0 * pitch + i0, is16f);
    float4 c10 = ReadFloat4(grid, j0 * pitch + i1, is16f);
    float4 c01 = ReadFloat4(grid, j1 * pitch + i0, is16f);
    float4 c11 = ReadFloat4(grid, j1 * pitch + i1, is16f);
    c00.x *= norm; c00.y *= norm; c00.z *= norm; c00.w *= norm;
    c10.x *= norm; c10.y *= norm; c10.z *= norm; c10.w *= norm;
    c01.x *= norm; c01.y *= norm; c01.z *= norm; c01.w *= norm;
    c11.x *= norm; c11.y *= norm; c11.z *= norm; c11.w *= norm;
    float w00 = (1.0f - fu) * (1.0f - fv);
    float w10 = fu * (1.0f - fv);
    float w01 = (1.0f - fu) * fv;
    float w11 = fu * fv;
    float4 o;
    o.z = c00.z * w00 + c10.z * w10 + c01.z * w01 + c11.z * w11;
    o.y = c00.y * w00 + c10.y * w10 + c01.y * w01 + c11.y * w11;
    o.x = c00.x * w00 + c10.x * w10 + c01.x * w01 + c11.x * w11;
    o.w = c00.w * w00 + c10.w * w10 + c01.w * w01 + c11.w * w11;
    return o;
}

#define MRD_TIMEGAIN_VALUES \
    ((int)(inImgPitch))((int)(inAccPitch))((int)(inCurPitch))((int)(inOutPitch))((int)(in16f)) \
    ((int)(inImgW))((int)(inImgH))((int)(inCurW))((int)(inCurH))((int)(inDstW))((int)(inDstH)) \
    ((int)(inOffX))((int)(inOffY))((int)(inGx))((int)(inGy))((int)(inInit))((int)(inHasImg))((int)(inPerChannel)) \
    ((float)(inWorldX0))((float)(inWorldY0))((float)(inLw))((float)(inLh))((float)(inLayerX0))((float)(inLayerY0)) \
    ((float)(inW))((float)(inNorm))((float)(inGMin))((float)(inGMax))((float)(inStrength)) \
    ((int)(inMPitch))((int)(inMW))((int)(inMH))((int)(inMMode))((float)(inMX0))((float)(inMY0))

#define MRD_TIME_VALUES \
    ((int)(inCurPitch))((int)(inFrmPitch))((int)(inAuxPitch))((int)(inAccPitch))((int)(inOutPitch))((int)(in16f)) \
    ((int)(inCurW))((int)(inCurH))((int)(inFrmW))((int)(inFrmH))((int)(inAuxW))((int)(inAuxH)) \
    ((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inFOffX))((int)(inFOffY)) \
    ((int)(inAOffX))((int)(inAOffY))((int)(inHasFrame))((int)(inHasAux))((int)(inOp))((int)(inSelMode)) \
    ((int)(inAffine))((int)(inOutMode))((int)(inLensOn))((int)(inBubN)) \
    ((float)(inW0))((float)(inW1))((float)(inW2))((float)(inW3)) \
    ((float)(inM0))((float)(inM1))((float)(inM2))((float)(inM3))((float)(inM4))((float)(inM5)) \
    ((float)(inSel))((float)(inWorldX0))((float)(inWorldY0))((float)(inLayerX0))((float)(inLayerY0))((float)(inLh)) \
    ((float)(inCurWt))((float)(inNorm))((float)(inMix))((float)(inSelScale))((float)(inSelBias)) \
    ((float)(inThr))((float)(inSoft))((float)(inTintR))((float)(inTintG))((float)(inTintB)) \
    ((float)(inLens))((float)(inBub))((float)(inBubCx))((float)(inBubCy))((float)(inBubR))

#endif  /* MRD_TIME_DEVICE_H */
