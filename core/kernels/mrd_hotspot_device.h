/* Shared GPU mirror of the hotspot finder (mrd/hotspot.h, core/src/hotspot.cpp):
** one thread scans the grid and writes (x, y, Lmax, 0) to a 1 x 1 world.
** Same statements, same order as the CPU. */
#ifndef MRD_HOTSPOT_DEVICE_H
#define MRD_HOTSPOT_DEVICE_H

GF_DEVICE_FUNCTION int MrdHotspotGridPos(int i, int g, int len) { return ((2 * i + 1) * len) / (2 * g); }

GF_DEVICE_FUNCTION float MrdHotspotLuma(GF_PTR_READ_ONLY(float4) src, int pitch, int w, int h, bool is16f, int gx,
                                        int gy, int lw, int lh, int box, int cx0, int cy0, int i, int j)
{
    int px = MrdHotspotGridPos(i, gx, lw) - cx0;
    int py = MrdHotspotGridPos(j, gy, lh) - cy0;
    int b = box < 0 ? 0 : (box > 4 ? 4 : box);
    float s = 0.0f;
    for (int dy = -b; dy <= b; ++dy)
        for (int dx = -b; dx <= b; ++dx)
        {
            int tx = px + dx;
            int ty = py + dy;
            if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
            float4 c = ReadFloat4(src, ty * pitch + tx, is16f);
            s += (0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x) * c.w;
        }
    return s / (float)((2 * b + 1) * (2 * b + 1));
}

GF_DEVICE_FUNCTION float4 MrdHotspotFind(GF_PTR_READ_ONLY(float4) src, int pitch, int w, int h, bool is16f, int gx,
                                         int gy, int lw, int lh, int box, int cx0, int cy0)
{
    int bi = 0;
    int bj = 0;
    float best = -1e30f;
    for (int j = 0; j < gy; ++j)
        for (int i = 0; i < gx; ++i)
        {
            float l = MrdHotspotLuma(src, pitch, w, h, is16f, gx, gy, lw, lh, box, cx0, cy0, i, j);
            if (l > best)
            {
                best = l;
                bi = i;
                bj = j;
            }
        }
    float sw = 0.0f;
    float sx = 0.0f;
    float sy = 0.0f;
    float thr = 0.5f * best;
    for (int j = bj - 2; j <= bj + 2; ++j)
        for (int i = bi - 2; i <= bi + 2; ++i)
        {
            if (i < 0 || j < 0 || i >= gx || j >= gy) continue;
            float wt = MrdHotspotLuma(src, pitch, w, h, is16f, gx, gy, lw, lh, box, cx0, cy0, i, j) - thr;
            if (wt <= 0.0f) continue;
            sw += wt;
            sx += wt * ((float)MrdHotspotGridPos(i, gx, lw) + 0.5f);
            sy += wt * ((float)MrdHotspotGridPos(j, gy, lh) + 0.5f);
        }
    float4 o;
    if (best > 0.0f && sw > 0.0f)
    {
        o.x = sx / sw;
        o.y = sy / sw;
    }
    else
    {
        o.x = (float)lw * 0.5f;
        o.y = (float)lh * 0.5f;
    }
    o.z = best > 0.0f ? best : 0.0f;
    o.w = 0.0f;
    return o;
}

GF_DEVICE_FUNCTION float MrdHotspotFade(float l, float minb)
{
    if (minb <= 0.0f) return 1.0f;
    float t = (l - minb) / 0.1f;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

/* MUST match mrd::MrdHotspotValues. */
#define MRD_HOTSPOT_VALUES \
    ((int)(inSrcPitch))((int)(inTPitch))((int)(in16f))((int)(inSrcW))((int)(inSrcH))((int)(inLw))((int)(inLh)) \
    ((int)(inGx))((int)(inGy))((int)(inBox))((int)(inCx0))((int)(inCy0))

/* The tracked gather (MrdGatherTracked): MRD_GATHER_VALUES (mrd_gather_device.h)
** + the light offset and fade threshold — MUST match mrd::MrdGatherTValues. */
#define MRD_GATHERT_VALUES \
    MRD_GATHER_VALUES ((float)(inTrackOffX))((float)(inTrackOffY))((float)(inMinB))

/* Several spots (MrdHotspots) and flares (MrdGatherTrackedMulti) — MUST match
** mrd::MrdHotspotsValues / mrd::MrdGatherTMValues. */
#define MRD_HOTSPOTS_VALUES MRD_HOTSPOT_VALUES ((int)(inN))((int)(inSep))
#define MRD_GATHERTM_VALUES MRD_GATHERT_VALUES ((int)(inSpots))

#endif  /* MRD_HOTSPOT_DEVICE_H */
