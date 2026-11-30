/* Shared GPU mirror of the averaged-cell mosaic (mrd/cellavg.h,
** core/src/cellavg.cpp): MrdCellAvgCells (one thread per cell: the
** premultiplied mean of its render pixels -> a cells world) and MrdCellAvg
** (each pixel shows its cell). Same statements, same order as the CPU. */
#ifndef MRD_CELLAVG_DEVICE_H
#define MRD_CELLAVG_DEVICE_H

GF_DEVICE_FUNCTION int MrdCellAvgIndex(int l, float invDs, float cell)
{
    return (int)floor(((float)l + 0.5f) * invDs / cell);
}

GF_DEVICE_FUNCTION float4 MrdCellAvgCell(GF_PTR_READ_ONLY(float4) src, int pitch, int w, int h, bool is16f, int kx,
                                         int ky, int sx0, int sy0, float invDsx, float invDsy, float cell)
{
    int x0 = (int)floor((float)kx * cell / invDsx) - 2;
    int x1 = (int)ceil((float)(kx + 1) * cell / invDsx) + 1;
    int y0 = (int)floor((float)ky * cell / invDsy) - 2;
    int y1 = (int)ceil((float)(ky + 1) * cell / invDsy) + 1;
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float al = 0.0f;
    float n = 0.0f;
    for (int ly = y0; ly <= y1; ++ly)
    {
        if (MrdCellAvgIndex(ly, invDsy, cell) != ky) continue;
        for (int lx = x0; lx <= x1; ++lx)
        {
            if (MrdCellAvgIndex(lx, invDsx, cell) != kx) continue;
            n += 1.0f;
            int sx = lx - sx0;
            int sy = ly - sy0;
            if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
            float4 c = ReadFloat4(src, sy * pitch + sx, is16f);
            r += c.z * c.w;
            g += c.y * c.w;
            b += c.x * c.w;
            al += c.w;
        }
    }
    float inv = n > 0.0f ? 1.0f / n : 0.0f;
    float4 o;
    o.z = r * inv;
    o.y = g * inv;
    o.x = b * inv;
    o.w = al * inv;
    return o;
}

/* MUST match mrd::MrdCellAvgValues. */
#define MRD_CELLAVG_VALUES \
    ((int)(inSrcPitch))((int)(inCPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW))((int)(inSrcH)) \
    ((int)(inDstW))((int)(inDstH))((int)(inCw))((int)(inCh))((int)(inKx0))((int)(inKy0))((int)(inLx0)) \
    ((int)(inLy0))((int)(inSx0))((int)(inSy0))((float)(inCell))((float)(inInvDsx))((float)(inInvDsy))

#endif  /* MRD_CELLAVG_DEVICE_H */
