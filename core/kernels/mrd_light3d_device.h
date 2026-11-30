/* 3-D relighting from a normal map: statement-for-statement mirror of
** mrd::Light3DRender (core/src/light3d.cpp). Keep in sync. GPU worlds are
** BGRA (.x blue, .y green, .z red, .w alpha). Values = MrdLight3DValues =
** MRD_LIGHT3D_VALUES. */
#ifndef MRD_LIGHT3D_DEVICE_H
#define MRD_LIGHT3D_DEVICE_H

GF_DEVICE_FUNCTION float4 MrdLight3DPixel(GF_PTR_READ_ONLY(float4) src, int srcPitch, int srcW, int srcH,
                                          GF_PTR_READ_ONLY(float4) nrm, int nPitch, int nW, int nH, int hasN,
                                          bool is16f, int x, int y, int offX, int offY, int nOffX, int nOffY,
                                          float layerX0, float layerY0, int nlights, float l0x, float l0y,
                                          float l0z, float l1x, float l1y, float l1z, float l2x, float l2y,
                                          float l2z, float l3x, float l3y, float l3z, float c0r, float c0g,
                                          float c0b, float c1r, float c1g, float c1b, float c2r, float c2g,
                                          float c2b, float c3r, float c3g, float c3b, float ambR, float ambG,
                                          float ambB, float kd, float ks, float shin, float falloff, int yUp,
                                          int showNormals)
{
    int nl = nlights < 1 ? 1 : (nlights > 4 ? 4 : nlights);
    int sx = x + offX;
    int sy = y + offY;
    float4 S;
    S.x = 0.0f; S.y = 0.0f; S.z = 0.0f; S.w = 0.0f;
    if (sx >= 0 && sy >= 0 && sx < srcW && sy < srcH) S = ReadFloat4(src, sy * srcPitch + sx, is16f);
    int nxi = x + nOffX;
    int nyi = y + nOffY;
    float4 N;
    N.x = 0.0f; N.y = 0.0f; N.z = 0.0f; N.w = 0.0f;
    if (hasN != 0 && nxi >= 0 && nyi >= 0 && nxi < nW && nyi < nH) N = ReadFloat4(nrm, nyi * nPitch + nxi, is16f);
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 1.0f;
    if (N.w > 1e-6f)
    {
        nx = 2.0f * N.z - 1.0f;
        ny = 2.0f * N.y - 1.0f;
        nz = 2.0f * N.x - 1.0f;
        if (yUp != 0) ny = -ny;
    }
    float l2 = nx * nx + ny * ny + nz * nz;
    if (l2 < 1e-12f)
    {
        nx = 0.0f;
        ny = 0.0f;
        nz = 1.0f;
    }
    else
    {
        float ninv = 1.0f / sqrt(l2);
        nx = nx * ninv;
        ny = ny * ninv;
        nz = nz * ninv;
    }
    float4 o;
    if (showNormals != 0)
    {
        o.z = 0.5f + 0.5f * nx;
        o.y = 0.5f - 0.5f * ny;
        o.x = 0.5f + 0.5f * nz;
        o.w = S.w;
        return o;
    }
    float lx = layerX0 + (float)x + 0.5f;
    float ly = layerY0 + (float)y + 0.5f;
    float dr = ambR;
    float dg = ambG;
    float db = ambB;
    float sr = 0.0f;
    float sg = 0.0f;
    float sb = 0.0f;
    for (int k = 0; k < nl; ++k)
    {
        float px = k == 0 ? l0x : (k == 1 ? l1x : (k == 2 ? l2x : l3x));
        float py = k == 0 ? l0y : (k == 1 ? l1y : (k == 2 ? l2y : l3y));
        float pz = k == 0 ? l0z : (k == 1 ? l1z : (k == 2 ? l2z : l3z));
        float cr = k == 0 ? c0r : (k == 1 ? c1r : (k == 2 ? c2r : c3r));
        float cg = k == 0 ? c0g : (k == 1 ? c1g : (k == 2 ? c2g : c3g));
        float cb = k == 0 ? c0b : (k == 1 ? c1b : (k == 2 ? c2b : c3b));
        float ux0 = px - lx;
        float uy0 = py - ly;
        float uz0 = pz;
        float d = sqrt(ux0 * ux0 + uy0 * uy0 + uz0 * uz0);
        float inv = 1.0f / (d > 1e-6f ? d : 1e-6f);
        float ux = ux0 * inv;
        float uy = uy0 * inv;
        float uz = uz0 * inv;
        float fall = 1.0f;
        if (falloff > 0.0f)
        {
            float q = d / falloff;
            fall = 1.0f / (1.0f + q * q);
        }
        float ndl = nx * ux + ny * uy + nz * uz;
        float df = (ndl > 0.0f ? ndl : 0.0f) * fall * kd;
        dr += df * cr;
        dg += df * cg;
        db += df * cb;
        if (ks > 0.0f && ndl > 0.0f)
        {
            float hx = ux;
            float hy = uy;
            float hz = uz + 1.0f;
            float hn = 1.0f / sqrt(hx * hx + hy * hy + hz * hz);
            float ndh = (nx * hx + ny * hy + nz * hz) * hn;
            float sp = ks * pow(ndh > 0.0f ? ndh : 0.0f, shin) * fall;
            sr += sp * cr;
            sg += sp * cg;
            sb += sp * cb;
        }
    }
    o.z = S.z * dr + sr;
    o.y = S.y * dg + sg;
    o.x = S.x * db + sb;
    o.w = S.w;
    return o;
}

/* MUST match mrd::MrdLight3DValues. */
#define MRD_LIGHT3D_VALUES \
    ((int)(inSrcPitch))((int)(inNPitch))((int)(inDstPitch))((int)(in16f)) \
    ((int)(inSrcW))((int)(inSrcH))((int)(inNW))((int)(inNH))((int)(inDstW))((int)(inDstH)) \
    ((int)(inOffX))((int)(inOffY))((int)(inNOffX))((int)(inNOffY))((int)(inHasN))((int)(inNLights)) \
    ((int)(inYUp))((int)(inShowNormals)) \
    ((float)(inLayerX0))((float)(inLayerY0)) \
    ((float)(inL0x))((float)(inL0y))((float)(inL0z))((float)(inL1x))((float)(inL1y))((float)(inL1z)) \
    ((float)(inL2x))((float)(inL2y))((float)(inL2z))((float)(inL3x))((float)(inL3y))((float)(inL3z)) \
    ((float)(inC0r))((float)(inC0g))((float)(inC0b))((float)(inC1r))((float)(inC1g))((float)(inC1b)) \
    ((float)(inC2r))((float)(inC2g))((float)(inC2b))((float)(inC3r))((float)(inC3g))((float)(inC3b)) \
    ((float)(inAmbR))((float)(inAmbG))((float)(inAmbB))((float)(inKd))((float)(inKs))((float)(inShin)) \
    ((float)(inFalloff))

#endif  /* MRD_LIGHT3D_DEVICE_H */
