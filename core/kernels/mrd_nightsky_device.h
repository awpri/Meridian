/* Shared GPU mirror of the night sky (mrd/nightsky.h, core/src/nightsky.cpp):
** MrdSkyStarPos / MrdSkyStarColor (mrd::SkyStarAt split in two: a star's
** image position, amplitude and sigma; its color) and MrdSkyPixel
** (mrd::SkyPixel: the pixel's direction, the sky cells within reach, the
** windowed Gaussians, the background). Same statements, same order as the
** CPU; change both together. Needs mrd_noise_device.h (MrdHash01). */
#ifndef MRD_NIGHTSKY_DEVICE_H
#define MRD_NIGHTSKY_DEVICE_H

#include "mrd_stars_table.h"

GF_CONSTANT(unsigned int) kMrdStarWords[2 * MRD_STAR_COUNT] = {MRD_STAR_WORDS};
GF_CONSTANT(unsigned int) kMrdSkyBandStart[MRD_SKY_BANDS + 1] = {MRD_SKY_BAND_START};
GF_CONSTANT(unsigned int) kMrdSkyCellStart[MRD_SKY_CELLS + 1] = {MRD_SKY_CELL_START};

GF_DEVICE_FUNCTION float MrdSkyClamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

GF_DEVICE_FUNCTION float MrdSkySmooth(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

/* Star k -> (x, y, amp, sigma) in layer render px (amp 0: not drawn). */
GF_DEVICE_FUNCTION float4 MrdSkyStarPos(int k, float m0, float m1, float m2, float m3, float m4, float m5, float m6,
                                        float m7, float m8, float u0, float u1, float u2, int fisheye, float focal,
                                        float ccx, float ccy, int hide, float magLimit, float brightness, float size,
                                        float twinkle, float tau, float extinction, unsigned int salt)
{
    float4 s;
    s.x = 0.0f;
    s.y = 0.0f;
    s.z = 0.0f;
    s.w = 1.0f;
    unsigned int w0 = kMrdStarWords[2 * k];
    unsigned int w1 = kMrdStarWords[2 * k + 1];
    float ra = (float)(w0 & 0xFFFFFFu) * 3.7450702829e-07f;
    float dec = (float)(w1 & 0xFFFFFFu) * 1.8725352527e-07f - 1.5707963268f;
    float vm = (float)(w0 >> 24) / 30.0f - 2.0f;
    float cd = cos(dec);
    float vx = cd * cos(ra);
    float vy = cd * sin(ra);
    float vz = sin(dec);
    float cx = m0 * vx + m1 * vy + m2 * vz;
    float cy = m3 * vx + m4 * vy + m5 * vz;
    float cz = m6 * vx + m7 * vy + m8 * vz;
    float sa = u0 * vx + u1 * vy + u2 * vz;
    if (hide != 0 && sa < 0.0f) return s;
    if (fisheye != 0)
    {
        float th = acos(cz < -1.0f ? -1.0f : (cz > 1.0f ? 1.0f : cz));
        float l = sqrt(cx * cx + cy * cy);
        s.x = l > 1e-9f ? ccx + focal * th * cx / l : ccx;
        s.y = l > 1e-9f ? ccy - focal * th * cy / l : ccy;
    }
    else
    {
        if (cz <= 1e-6f) return s;
        s.x = ccx + focal * cx / cz;
        s.y = ccy - focal * cy / cz;
    }
    float air = 1.0f / (sa > 0.05f ? sa : 0.05f);
    float ve = vm + extinction * (air - 1.0f);
    float fade = 1.0f - MrdSkySmooth(magLimit - 0.5f, magLimit, ve);
    if (fade <= 0.0f) return s;
    float sf = sqrt(exp(-0.9210340372f * (ve - 1.0f)));
    float ph = tau + MrdHash01((unsigned int)k, 7u, salt) * 97.0f;
    float fi = floor(ph);
    float fr = ph - fi;
    float h0 = MrdHash01((unsigned int)k, (unsigned int)(int)fi, salt);
    float h1 = MrdHash01((unsigned int)k, (unsigned int)((int)fi + 1), salt);
    float n = h0 + (h1 - h0) * fr * fr * (3.0f - 2.0f * fr);
    float lowk = (air - 1.0f) / 3.0f;
    float tw = 1.0f + twinkle * (2.0f * n - 1.0f) * (0.5f + 0.5f * (lowk < 1.0f ? lowk : 1.0f));
    s.z = brightness * sf * fade * tw;
    s.w = size * (0.7f + 0.3f * (sf < 4.0f ? sf : 4.0f));
    return s;
}

/* Star k's color (blackbody fit, normalized, mixed toward white) in .x .y .z. */
GF_DEVICE_FUNCTION float4 MrdSkyStarColor(int k, float color)
{
    unsigned int w1 = kMrdStarWords[2 * k + 1];
    float temp = 2000.0f * exp((float)(w1 >> 24) * 0.0117479697f);
    float t = temp / 100.0f;
    float br = t <= 66.0f ? 1.0f : MrdSkyClamp01(1.29293618606f * pow(t - 60.0f, -0.1332047592f));
    float bg = t <= 66.0f ? MrdSkyClamp01(0.39008157877f * log(t) - 0.63184144379f)
                          : MrdSkyClamp01(1.1298908609f * pow(t - 60.0f, -0.0755148492f));
    float bb = t >= 66.0f ? 1.0f
                          : (t <= 19.0f ? 0.0f : MrdSkyClamp01(0.54320678911f * log(t - 10.0f) - 1.19625408914f));
    float mx = br > bg ? br : bg;
    mx = mx > bb ? mx : bb;
    mx = mx > 1e-6f ? mx : 1e-6f;
    float4 o;
    o.x = 1.0f + (br / mx - 1.0f) * color;
    o.y = 1.0f + (bg / mx - 1.0f) * color;
    o.z = 1.0f + (bb / mx - 1.0f) * color;
    o.w = 0.0f;
    return o;
}

/* Mirrors mrd::SkyPixel at layer render coords (lx, ly); src / result BGRA. */
GF_DEVICE_FUNCTION float4 MrdSkyPixel(float4 src, float lx, float ly, float m0, float m1, float m2, float m3,
                                      float m4, float m5, float m6, float m7, float m8, float u0, float u1, float u2,
                                      float p0, float p1, float p2, int fisheye, float focal, float ccx, float ccy,
                                      float reach, float magLimit, float brightness, float size, float color,
                                      float twinkle, float tau, float extinction, unsigned int salt, int hide,
                                      int mode, float skyR, float skyG, float skyB, float glowR, float glowG,
                                      float glowB, float glowAmount, float glowHeight, float groundR, float groundG,
                                      float groundB)
{
    float px = (lx - ccx) / focal;
    float py = (ccy - ly) / focal;
    float dx;
    float dy;
    float dz;
    bool valid = true;
    if (fisheye != 0)
    {
        float th = sqrt(px * px + py * py);
        valid = th <= 3.14159265f;
        float st = sin(th);
        dx = th > 1e-9f ? st * px / th : 0.0f;
        dy = th > 1e-9f ? st * py / th : 0.0f;
        dz = cos(th);
    }
    else
    {
        float inv = 1.0f / sqrt(px * px + py * py + 1.0f);
        dx = px * inv;
        dy = py * inv;
        dz = inv;
    }
    float sap = p0 * dx + p1 * dy + p2 * dz;
    float ar = 0.0f;
    float ag = 0.0f;
    float ab = 0.0f;
    if (valid)
    {
        float vx = m0 * dx + m3 * dy + m6 * dz;
        float vy = m1 * dx + m4 * dy + m7 * dz;
        float vz = m2 * dx + m5 * dy + m8 * dz;
        float decp = asin(vz < -1.0f ? -1.0f : (vz > 1.0f ? 1.0f : vz));
        float rap = atan2(vy, vx);
        rap = rap < 0.0f ? rap + 6.2831853072f : rap;
        int b0 = (int)floor((decp - reach + 1.5707963268f) / 0.0698131701f);
        int b1 = (int)floor((decp + reach + 1.5707963268f) / 0.0698131701f);
        b0 = b0 < 0 ? 0 : b0;
        b1 = b1 > MRD_SKY_BANDS - 1 ? MRD_SKY_BANDS - 1 : b1;
        float hs = sin(0.5f * reach);
        for (int b = b0; b <= b1; ++b)
        {
            int nb = (int)(kMrdSkyBandStart[b + 1] - kMrdSkyBandStart[b]);
            float lo = -1.5707963268f + (float)b * 0.0698131701f;
            float hi = lo + 0.0698131701f;
            lo = lo > decp - reach ? lo : decp - reach;
            hi = hi < decp + reach ? hi : decp + reach;
            lo = lo < 0.0f ? -lo : lo;
            hi = hi < 0.0f ? -hi : hi;
            float cdm = cos(lo > hi ? lo : hi);
            int i0 = 0;
            int i1 = nb - 1;
            if (cdm > 1e-6f && hs < cdm)
            {
                float dra = 2.0f * asin(hs / cdm);
                i0 = (int)floor((rap - dra) / 6.2831853072f * (float)nb);
                i1 = (int)floor((rap + dra) / 6.2831853072f * (float)nb);
                if (i1 - i0 + 1 >= nb)
                {
                    i0 = 0;
                    i1 = nb - 1;
                }
            }
            for (int i = i0; i <= i1; ++i)
            {
                int c = (int)kMrdSkyBandStart[b] + (i % nb + nb) % nb;
                for (unsigned int k = kMrdSkyCellStart[c]; k < kMrdSkyCellStart[c + 1]; ++k)
                {
                    if ((float)(kMrdStarWords[2 * k] >> 24) / 30.0f - 2.0f > magLimit) break;
                    float4 s = MrdSkyStarPos((int)k, m0, m1, m2, m3, m4, m5, m6, m7, m8, u0, u1, u2, fisheye, focal,
                                             ccx, ccy, hide, magLimit, brightness, size, twinkle, tau, extinction,
                                             salt);
                    if (s.z == 0.0f) continue;
                    float ex = lx - s.x;
                    float ey = ly - s.y;
                    float d2 = ex * ex + ey * ey;
                    float r2 = 9.0f * s.w * s.w;
                    if (d2 >= r2) continue;
                    float q = 1.0f - d2 / r2;
                    float w = s.z * exp(-0.5f * d2 / (s.w * s.w)) * q * q;
                    float4 col = MrdSkyStarColor((int)k, color);
                    ar += w * col.x;
                    ag += w * col.y;
                    ab += w * col.z;
                }
            }
        }
    }
    float4 o;
    if (mode == 2)
    {
        float br;
        float bg;
        float bb;
        if (hide != 0 && sap < 0.0f)
        {
            br = groundR;
            bg = groundG;
            bb = groundB;
        }
        else
        {
            float alt = asin(sap < -1.0f ? -1.0f : (sap > 1.0f ? 1.0f : sap));
            float g = glowAmount * exp(-(alt > 0.0f ? alt : 0.0f) / glowHeight);
            br = skyR + glowR * g;
            bg = skyG + glowG * g;
            bb = skyB + glowB * g;
        }
        o.z = br + ar;
        o.y = bg + ag;
        o.x = bb + ab;
        o.w = 1.0f;
        return o;
    }
    float ga = ar > ag ? ar : ag;
    ga = ga > ab ? ga : ab;
    ga = ga > 1.0f ? 1.0f : (ga < 0.0f ? 0.0f : ga);
    float oa = src.w + ga * (1.0f - src.w);
    float inv2 = 1.0f / (oa > 1e-6f ? oa : 1e-6f);
    o.z = (src.z * src.w + ar) * inv2;
    o.y = (src.y * src.w + ag) * inv2;
    o.x = (src.x * src.w + ab) * inv2;
    o.w = oa;
    return o;
}

/* MUST match mrd::MrdNightSkyValues. */
#define MRD_NIGHTSKY_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inDstW))((int)(inDstH))((int)(inOffX)) \
    ((int)(inOffY))((int)(inFisheye))((int)(inHide))((int)(inMode))((int)(inSalt))((float)(inLayerX0)) \
    ((float)(inLayerY0))((float)(inM0))((float)(inM1))((float)(inM2))((float)(inM3))((float)(inM4)) \
    ((float)(inM5))((float)(inM6))((float)(inM7))((float)(inM8))((float)(inU0))((float)(inU1))((float)(inU2)) \
    ((float)(inP0))((float)(inP1))((float)(inP2))((float)(inFocal))((float)(inCx))((float)(inCy)) \
    ((float)(inReach))((float)(inMagLimit))((float)(inBrightness))((float)(inSize))((float)(inColor)) \
    ((float)(inTwinkle))((float)(inTau))((float)(inExtinction))((float)(inSkyR))((float)(inSkyG)) \
    ((float)(inSkyB))((float)(inGlowR))((float)(inGlowG))((float)(inGlowB))((float)(inGlowAmount)) \
    ((float)(inGlowHeight))((float)(inGroundR))((float)(inGroundG))((float)(inGroundB))

#endif  /* MRD_NIGHTSKY_DEVICE_H */
