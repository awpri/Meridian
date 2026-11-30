/* Edge rays with a Matte: tap-for-tap mirror of mrd::RaysMattePixel
** (core/src/gather.cpp). Keep in sync. Include after mrd_gather_device.h
** (MrdGTap, MrdGLightOver). GPU worlds are BGRA (.x blue, .y green, .z red,
** .w alpha). Values = MrdRaysMatteValues = MRD_RAYSMATTE_VALUES. */
#ifndef MRD_RAYSMATTE_DEVICE_H
#define MRD_RAYSMATTE_DEVICE_H

GF_DEVICE_FUNCTION float4 MrdRaysMattePixel(GF_PTR_READ_ONLY(float4) src, int pitch, int w, int h,
                                            GF_PTR_READ_ONLY(float4) mat, int mPitch, int mW, int mH,
                                            bool is16f, int x, int y, int offX, int offY, float layerX0,
                                            float layerY0, int edge, int i0, int mtype, float mx0,
                                            float my0, float p0, float p1, float p2, float p3, float p5,
                                            float p6, float p7, float p8, float p9, float p10, float p15)
{
    int cx = x + offX;
    int cy = y + offY;
    int n = i0 < 1 ? 1 : i0;
    float lx = layerX0 + (float)x + 0.5f;
    float ly = layerY0 + (float)y + 0.5f;
    float sx0 = layerX0 - (float)offX;
    float sy0 = layerY0 - (float)offY;
    float ar = 0.0f;
    float ag = 0.0f;
    float ab = 0.0f;
    for (int s = 0; s < n; ++s)
    {
        float t = ((float)s + 0.5f) / (float)n * p2;
        float qx = lx + (p0 - lx) * t;
        float qy = ly + (p1 - ly) * t;
        float wt = exp(-p6 * t);
        int ix = (int)floor(qx - sx0);
        int iy = (int)floor(qy - sy0);
        float l[9];
        for (int j = 0; j < 3; ++j)
        {
            for (int i = 0; i < 3; ++i)
            {
                float4 c = MrdGTap(src, pitch, w, h, ix + i - 1, iy + j - 1, 1, is16f);
                l[j * 3 + i] = (0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x) * c.w;
            }
        }
        float gx = (l[2] + 2.0f * l[5] + l[8]) - (l[0] + 2.0f * l[3] + l[6]);
        float gy = (l[6] + 2.0f * l[7] + l[8]) - (l[0] + 2.0f * l[1] + l[2]);
        float m = sqrt(gx * gx + gy * gy) * 0.25f * p10 - p3;
        m = m < 0.0f ? 0.0f : (m > 1.0f ? 1.0f : m);
        float4 mc = MrdGTap(mat, mPitch, mW, mH, (int)floor(qx - mx0), (int)floor(qy - my0), 1, is16f);
        float mr;
        float mg;
        float mb;
        if (mtype == 2)
        {
            mr = mc.z * mc.w;
            mg = mc.y * mc.w;
            mb = mc.x * mc.w;
        }
        else
        {
            mr = (0.2126f * mc.z + 0.7152f * mc.y + 0.0722f * mc.x) * mc.w;
            mg = mr;
            mb = mr;
        }
        mr = mr > 0.0f ? mr : 0.0f;
        mg = mg > 0.0f ? mg : 0.0f;
        mb = mb > 0.0f ? mb : 0.0f;
        ar += wt * m * mr;
        ag += wt * m * mg;
        ab += wt * m * mb;
    }
    float k = p5 / (float)n;
    return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), ar * k * p7, ag * k * p8,
                         ab * k * p9, p15 > 0.5f ? 1 : 0);
}

/* MUST match mrd::MrdRaysMatteValues. */
#define MRD_RAYSMATTE_VALUES \
    MRD_GATHER_VALUES \
    ((int)(inMPitch))((int)(inMW))((int)(inMH))((int)(inMType)) \
    ((float)(inMX0))((float)(inMY0))

#endif  /* MRD_RAYSMATTE_DEVICE_H */
