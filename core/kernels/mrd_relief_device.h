/* Shared GPU mirror of the relief & screen engine (mrd/relief.h,
** core/src/relief.cpp). Statement-for-statement, same order; change both
** together. Include after mrd_noise_device.h, mrd_warp_device.h,
** mrd_gather_device.h (MrdGTap, MrdGSampleRel, MrdGatherBlurWeight) and
** mrd_texture_device.h (MrdEvoFbm01, the noise lens). The
** smoothed plane is premultiplied BGRA with a bd-px border around dst.
** BGRA: .x b .y g .z r .w a. */
#ifndef MRD_RELIEF_DEVICE_H
#define MRD_RELIEF_DEVICE_H

/* Height of a premultiplied plane value. */
GF_DEVICE_FUNCTION float MrdReliefHeight(float4 p)
{
    return 0.2126f * p.z + 0.7152f * p.y + 0.0722f * p.x;
}

GF_DEVICE_FUNCTION float MrdRlRange(float dr, float dg, float db, float da, float range)
{
    if (range <= 0.0f) return 1.0f;
    return exp(-(dr * dr + dg * dg + db * db + da * da) / (2.0f * range * range));
}

/* A lens-plane tap: the bumps pixel (transparent outside; the edge pixel repeated when planeHold), or the noise lens
** (straight BGRA). */
GF_DEVICE_FUNCTION float4 MrdRlLens(GF_PTR_READ_ONLY(float4) b, int pitch, int w, int h, bool is16f,
                                    int ix, int iy, int lensNoise, float lx0, float ly0,
                                    float invDsx, float invDsy, float cell, unsigned int salt,
                                    int oct, float evo, int planeHold)
{
    if (lensNoise)
    {
        float v = MrdEvoFbm01((lx0 + (float)ix + 0.5f) * invDsx, (ly0 + (float)iy + 0.5f) * invDsy, cell,
                              salt, oct, evo);
        float4 o;
        o.x = v;
        o.y = v;
        o.z = v;
        o.w = 1.0f;
        return o;
    }
    return MrdGTap(b, pitch, w, h, ix, iy, planeHold ? 4 : 1, is16f);
}

/* H pass: premultiplied blur around bumps (bx, by); transparent outside (the edge pixel repeated with planeHold). */
GF_DEVICE_FUNCTION float4 MrdReliefHPixelEx(GF_PTR_READ_ONLY(float4) b, int pitch, int w, int h,
                                            bool is16f, int bx, int by, int r, float wd, float range,
                                            int lensNoise, float lx0, float ly0, float invDsx,
                                            float invDsy, float cell, unsigned int salt, int oct,
                                            float evo, int planeHold)
{
    float4 c0 = MrdRlLens(b, pitch, w, h, is16f, bx, by, lensNoise, lx0, ly0, invDsx, invDsy, cell, salt,
                          oct, evo, planeHold);
    float qr = c0.z * c0.w;
    float qg = c0.y * c0.w;
    float qb = c0.x * c0.w;
    float sr = 0.0f;
    float sg = 0.0f;
    float sb = 0.0f;
    float sa = 0.0f;
    float ws = 0.0f;
    for (int k = -r; k <= r; ++k)
    {
        float4 c = MrdRlLens(b, pitch, w, h, is16f, bx + k, by, lensNoise, lx0, ly0, invDsx, invDsy, cell,
                             salt, oct, evo, planeHold);
        float pr = c.z * c.w;
        float pg = c.y * c.w;
        float pb = c.x * c.w;
        float wk = MrdGatherBlurWeight(k, wd, 1) * MrdRlRange(pr - qr, pg - qg, pb - qb, c.w - c0.w, range);
        sr += wk * pr;
        sg += wk * pg;
        sb += wk * pb;
        sa += wk * c.w;
        ws += wk;
    }
    float inv = ws > 0.0f ? 1.0f / ws : 0.0f;
    float4 o;
    o.z = sr * inv;
    o.y = sg * inv;
    o.x = sb * inv;
    o.w = sa * inv;
    return o;
}

/* The original H pass (transparent outside): every relief kernel that has no Depth Source (no estimated plane to hold) calls this one. */
GF_DEVICE_FUNCTION float4 MrdReliefHPixel(GF_PTR_READ_ONLY(float4) b, int pitch, int w, int h,
                                          bool is16f, int bx, int by, int r, float wd, float range,
                                          int lensNoise, float lx0, float ly0, float invDsx,
                                          float invDsy, float cell, unsigned int salt, int oct,
                                          float evo)
{
    return MrdReliefHPixelEx(b, pitch, w, h, is16f, bx, by, r, wd, range, lensNoise, lx0, ly0, invDsx, invDsy, cell,
                             salt, oct, evo, 0);
}

/* V pass: plane(x, y) = sum_k w(k) inter(x, y + r + k). */
GF_DEVICE_FUNCTION float4 MrdReliefVPixel(GF_PTR_READ_ONLY(float4) inter, int pitch, bool is16f,
                                          int x, int y, int r, float wd, float range)
{
    float4 c0 = ReadFloat4(inter, (y + r) * pitch + x, is16f);
    float sr = 0.0f;
    float sg = 0.0f;
    float sb = 0.0f;
    float sa = 0.0f;
    float ws = 0.0f;
    for (int k = -r; k <= r; ++k)
    {
        float4 c = ReadFloat4(inter, (y + r + k) * pitch + x, is16f);
        float wk = MrdGatherBlurWeight(k, wd, 1) * MrdRlRange(c.z - c0.z, c.y - c0.y, c.x - c0.x, c.w - c0.w, range);
        sr += wk * c.z;
        sg += wk * c.y;
        sb += wk * c.x;
        sa += wk * c.w;
        ws += wk;
    }
    float inv = ws > 0.0f ? 1.0f / ws : 0.0f;
    float4 o;
    o.z = sr * inv;
    o.y = sg * inv;
    o.x = sb * inv;
    o.w = sa * inv;
    return o;
}

/* Plane value at dst (x, y). */
GF_DEVICE_FUNCTION float4 MrdRlAt(GF_PTR_READ_ONLY(float4) hp, int pitch, int bd, bool is16f,
                                  int x, int y)
{
    return ReadFloat4(hp, (y + bd) * pitch + x + bd, is16f);
}

/* Plain bilinear on the (premultiplied) plane at (x, y) + (ox, oy), clamped. */
GF_DEVICE_FUNCTION float4 MrdRlSample(GF_PTR_READ_ONLY(float4) hp, int pitch, int pw, int ph,
                                      int bd, bool is16f, int x, int y, float ox, float oy)
{
    float x0f = floor(ox);
    float y0f = floor(oy);
    float tx = ox - x0f;
    float ty = oy - y0f;
    int x0 = x + (int)x0f;
    int y0 = y + (int)y0f;
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 0.0f;
    for (int j = 0; j < 2; ++j)
    {
        int iy = y0 + j + bd;
        iy = iy < 0 ? 0 : (iy > ph - 1 ? ph - 1 : iy);
        float wy = j == 0 ? 1.0f - ty : ty;
        for (int i = 0; i < 2; ++i)
        {
            int ix = x0 + i + bd;
            ix = ix < 0 ? 0 : (ix > pw - 1 ? pw - 1 : ix);
            float w = (i == 0 ? 1.0f - tx : tx) * wy;
            float4 c = ReadFloat4(hp, iy * pitch + ix, is16f);
            r += c.z * w;
            g += c.y * w;
            b += c.x * w;
            a += c.w * w;
        }
    }
    float4 o;
    o.z = r;
    o.y = g;
    o.x = b;
    o.w = a;
    return o;
}

GF_DEVICE_FUNCTION float MrdRlBand(float d, float R, float e)
{
    float hi = d + e < R ? d + e : R;
    float lo = d - e > -R ? d - e : -R;
    float c = (hi - lo) / (2.0f * e);
    return c > 0.0f ? (c < 1.0f ? c : 1.0f) : 0.0f;
}

GF_DEVICE_FUNCTION float MrdRlSmooth(float e0, float e1, float x)
{
    if (e1 <= e0) return x < e0 ? 0.0f : 1.0f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

GF_DEVICE_FUNCTION float MrdRlEdge(GF_PTR_READ_ONLY(float4) hp, int pitch, int bd, bool is16f, int x,
                                   int y, float gx, float gy, float edgeGain, float edgeThr,
                                   float edgeSoft)
{
    if (edgeGain <= 0.0f) return 0.0f;
    float sx = gx * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x + 1, y)) -
                     MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x - 1, y)));
    float sy = gy * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y + 1)) -
                     MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y - 1)));
    float m = sqrt(sx * sx + sy * sy) * edgeGain;
    return MrdRlSmooth(edgeThr, edgeThr + edgeSoft, m);
}

GF_DEVICE_FUNCTION float MrdRlMag(GF_PTR_READ_ONLY(float4) hp, int pitch, int bd, bool is16f, int x,
                                  int y, float gx, float gy)
{
    float sx = gx * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x + 1, y)) -
                     MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x - 1, y)));
    float sy = gy * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y + 1)) -
                     MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y - 1)));
    return sqrt(sx * sx + sy * sy);
}

GF_DEVICE_FUNCTION float MrdRlStraight(float c, float a) { return a > 1e-6f ? c / a : 1.0f; }

GF_DEVICE_FUNCTION float MrdRlClamp01b(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

/* Circle of confusion (render px) of a premultiplied depth-plane value. */
GF_DEVICE_FUNCTION float MrdRlCoC(float4 p, int depthInvert, float zfocus, float zdof, float zrange, float zmax)
{
    float d = MrdRlClamp01b(MrdReliefHeight(p));
    if (depthInvert) d = 1.0f - d;
    float dd = d - zfocus;
    float z = (dd < 0.0f ? -dd : dd) - zdof;
    return zmax * MrdRlClamp01b((z > 0.0f ? z : 0.0f) / (zrange > 1e-4f ? zrange : 1e-4f));
}

GF_DEVICE_FUNCTION float MrdRlClamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

GF_DEVICE_FUNCTION float MrdRlDot(float u, float v, float d, float e)
{
    if (d <= 1e-4f) return 0.0f;
    if (d >= 1.0f - 1e-4f) return 1.0f;
    float au = u < 0.0f ? -u : u;
    float av = v < 0.0f ? -v : v;
    if (au + av > 1.0f)
    {
        float cu = au - 1.0f;
        float cv = av - 1.0f;
        float hr = 2.0f - 2.0f * d;
        return 1.0f - MrdRlBand(sqrt(cu * cu + cv * cv), sqrt(hr > 0.0f ? hr : 0.0f), e);
    }
    return MrdRlBand(sqrt(u * u + v * v), sqrt(2.0f * d), e);
}

/* Screen cell of layer point (lx, ly): returns (u, v, ox, oy) as float4
** .x u .y v .z ox .w oy (not a color). */
GF_DEVICE_FUNCTION float4 MrdRlScreen(float lx, float ly, float C, float cs, float sn)
{
    float ru = lx * cs + ly * sn;
    float rv = -lx * sn + ly * cs;
    float fu = floor(ru / C);
    float fv = floor(rv / C);
    float cu = (fu + 0.5f) * C;
    float cv = (fv + 0.5f) * C;
    float4 c;
    c.x = (ru / C - fu) * 2.0f - 1.0f;
    c.y = (rv / C - fv) * 2.0f - 1.0f;
    c.z = cu * cs - cv * sn - lx;
    c.w = cu * sn + cv * cs - ly;
    return c;
}

GF_DEVICE_FUNCTION float4 MrdRlScreenPixel(
    GF_PTR_READ_ONLY(float4) hp, int pitch, int pw, int ph, int bd, GF_PTR_READ_ONLY(float4) src, int srcPitch,
    int srcW, int srcH, bool is16f, int x, int y, int offX, int offY, int mode, float layerX0,
    float layerY0, float cell, float cs0, float cs1, float cs2, float cs3, float sn0, float sn1,
    float sn2, float sn3, int screens, float ir, float ig, float ib, float pr, float pg, float pb,
    float ringX, float ringY, float gx, float gy, float lo0, float lo1, float lo2, float lo3,
    float hi0, float hi1, float hi2, float hi3, float lw, float strokeLen, float jitter,
    unsigned int salt, float edgeGain, float edgeThr, float edgeSoft, int levels, float posterSoft,
    int edgeKind, float edgePow, float hue, int edgeAdd, int matteLuma, int matteInvert,
    int matteMultiply, int showMatte, int fogKind, int depthInvert, float fogNear, float fogFar,
    float fogDensity, float fogAmount, int zkind, int zblades, int zshow, float zfocus, float zdof,
    float zrange, float zmax, float zrot, float zgamma, int samples, float amtL, float amtC, float skinCb,
    float skinCr, float skinRange, float bright, float warmth, int nlights, float l0x, float l0y, float l0z,
    float l1x, float l1y, float l1z, float c0r, float c0g, float c0b, float c1r, float c1g, float c1b,
    float lfall, float ambient, float ks, float shin)
{
    float4 S0 = MrdGTap(src, srcPitch, srcW, srcH, x + offX, y + offY, 4, is16f);
    float lx = layerX0 + (float)x + 0.5f;
    float ly = layerY0 + (float)y + 0.5f;
    float e = 1.0f / cell;
    float4 o;
    if (mode == 7)
    {
        float dx = lx - ringX;
        float dy = ly - ringY;
        float t = sqrt(dx * dx + dy * dy) / cell;
        float f = t - floor(t) - 0.5f;
        float4 p = MrdRlAt(hp, pitch, bd, is16f, x, y);
        float d = MrdRlClamp01(1.0f - MrdRlStraight(MrdReliefHeight(p), p.w));
        float cov = MrdRlBand(f < 0.0f ? -f : f, 0.5f * d, 0.5f * e);
        o.z = pr + (ir - pr) * cov;
        o.y = pg + (ig - pg) * cov;
        o.x = pb + (ib - pb) * cov;
        o.w = S0.w;
        return o;
    }
    if (mode == 16 || mode == 17)
    {
        float4 p = MrdRlAt(hp, pitch, bd, is16f, x, y);
        float inv = p.w > 1e-6f ? 1.0f / p.w : 0.0f;
        float qr = p.z * inv;
        float qg = p.y * inv;
        float qb = p.x * inv;
        float ys = 0.2126f * S0.z + 0.7152f * S0.y + 0.0722f * S0.x;
        float yp = 0.2126f * qr + 0.7152f * qg + 0.0722f * qb;
        float cbs = (S0.x - ys) / 1.8556f;
        float crs = (S0.z - ys) / 1.5748f;
        float cbp = (qb - yp) / 1.8556f;
        float crp = (qr - yp) / 1.5748f;
        float kl = 0.0f;
        float kc = 0.0f;
        float m = 0.0f;
        if (mode == 16)
        {
            m = MrdRlEdge(hp, pitch, bd, is16f, x, y, gx, gy, edgeGain, edgeThr, edgeSoft);
            if (showMatte)
            {
                o.z = m;
                o.y = m;
                o.x = m;
                o.w = 1.0f;
                return o;
            }
            kl = amtL * (1.0f - m);
            kc = amtC * (1.0f - m);
        }
        else
        {
            float dcb = cbs - skinCb;
            float dcr = crs - skinCr;
            float dc = sqrt(dcb * dcb + dcr * dcr) / (skinRange > 1e-4f ? skinRange : 1e-4f);
            m = (1.0f - MrdRlSmooth(0.5f, 1.0f, dc)) * MrdRlSmooth(lo0 - 0.1f, lo0, ys) *
                (1.0f - MrdRlSmooth(hi0, hi0 + 0.1f, ys)) * S0.w;
            if (showMatte)
            {
                o.z = m;
                o.y = m;
                o.x = m;
                o.w = 1.0f;
                return o;
            }
            kl = amtL * m;
            kc = amtL * m;
        }
        float yy = ys + (yp - ys) * kl;
        float cb = cbs + (cbp - cbs) * kc;
        float cr = crs + (crp - crs) * kc;
        float gain = 1.0f;
        if (mode == 17)
        {
            gain = 1.0f + bright * m;
            cr = cr + warmth * 0.05f * m;
            cb = cb - warmth * 0.05f * m;
        }
        float rr = yy + 1.5748f * cr;
        float bb = yy + 1.8556f * cb;
        float gg = (yy - 0.2126f * rr - 0.0722f * bb) / 0.7152f;
        o.z = rr * gain;
        o.y = gg * gain;
        o.x = bb * gain;
        o.w = S0.w;
        return o;
    }
    if (mode == 18)
    {
        float sx = gx * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x + 1, y)) -
                         MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x - 1, y)));
        float sy = gy * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y + 1)) -
                         MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y - 1)));
        float inv = 1.0f / sqrt(1.0f + sx * sx + sy * sy);
        float nx = -sx * inv;
        float ny = -sy * inv;
        float nz = inv;
        float dr = ambient;
        float dg = ambient;
        float db = ambient;
        float sr = 0.0f;
        float sg = 0.0f;
        float sb = 0.0f;
        int nl = nlights < 1 ? 1 : (nlights > 2 ? 2 : nlights);
        for (int k = 0; k < nl; ++k)
        {
            float px = k == 0 ? l0x : l1x;
            float py = k == 0 ? l0y : l1y;
            float pz = k == 0 ? l0z : l1z;
            float cr = k == 0 ? c0r : c1r;
            float cg = k == 0 ? c0g : c1g;
            float cb = k == 0 ? c0b : c1b;
            float vx = px - lx;
            float vy = py - ly;
            float vz = pz;
            float dist = sqrt(vx * vx + vy * vy + vz * vz);
            float il = dist > 1e-6f ? 1.0f / dist : 0.0f;
            float ux = vx * il;
            float uy = vy * il;
            float uz = vz * il;
            float ndl = nx * ux + ny * uy + nz * uz;
            float q = dist / (lfall > 1e-3f ? lfall : 1e-3f);
            float fall = 1.0f / (1.0f + q * q);
            float d = (ndl > 0.0f ? ndl : 0.0f) * fall;
            dr += d * cr;
            dg += d * cg;
            db += d * cb;
            if (ks > 0.0f)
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
        o.z = S0.z * dr + sr;
        o.y = S0.y * dg + sg;
        o.x = S0.x * db + sb;
        o.w = S0.w;
        return o;
    }
    if (mode == 15)
    {
        int edges = zkind == 5 ? 1 : 0;
        float R = edges != 0 ? zmax * MrdRlSmooth(edgeThr, edgeThr + edgeSoft,
                                                  edgeGain * MrdRlMag(hp, pitch, bd, is16f, x, y, gx, gy))
                             : MrdRlCoC(MrdRlAt(hp, pitch, bd, is16f, x, y), depthInvert, zfocus, zdof, zrange, zmax);
        if (zshow == 2)
        {
            float v = R / (zmax > 1e-6f ? zmax : 1e-6f);
            o.z = v;
            o.y = v;
            o.x = v;
            o.w = 1.0f;
            return o;
        }
        if (zshow == 3)
        {
            float k = R < 0.5f ? 0.5f : 0.0f;
            o.z = S0.z + (ir - S0.z) * k;
            o.y = S0.y + (ig - S0.y) * k;
            o.x = S0.x + (ib - S0.x) * k;
            o.w = S0.w;
            return o;
        }
        if (R <= 1e-3f) return S0;
        int cx = x + offX;
        int cy = y + offY;
        int ns = samples < 4 ? 4 : (samples > 512 ? 512 : samples);
        int nb = zblades < 3 ? 3 : (zblades > 12 ? 12 : zblades);
        float accR = 0.0f;
        float accG = 0.0f;
        float accB = 0.0f;
        float accA = 0.0f;
        float accW = 0.0f;
        for (int i = 0; i < ns; ++i)
        {
            float t = ((float)i + 0.5f) / (float)ns;
            float rho = R * sqrt(t);
            float an = (float)i * 2.39996322972865332f + zrot;
            float ox = rho * cos(an);
            float oy = rho * sin(an);
            float kw = 1.0f;
            if (zkind == 1 || edges != 0)
            {
                kw = exp(-2.0f * t);
            }
            else if (zkind == 3)
            {
                float md = -1e30f;
                for (int k = 0; k < nb; ++k)
                {
                    float th = zrot + ((float)k + 0.5f) * 6.28318530717958647692f / (float)nb;
                    float d = ox * cos(th) + oy * sin(th);
                    md = d > md ? d : md;
                }
                kw = 1.0f - MrdRlSmooth(R - 1.0f, R, md / cos(3.14159265f / (float)nb));
            }
            else if (zkind == 4)
            {
                kw = 0.15f + MrdRlSmooth(0.55f, 0.9f, sqrt(t));
            }
            float wgt = kw;
            if (edges == 0)
            {
                float Rs = MrdRlCoC(MrdRlSample(hp, pitch, pw, ph, bd, is16f, x, y, ox, oy), depthInvert, zfocus,
                                    zdof, zrange, zmax);
                wgt = kw * MrdRlClamp01(Rs - rho + 1.0f);
            }
            if (wgt <= 0.0f) continue;
            float4 c = MrdGSampleRel(src, srcPitch, srcW, srcH, cx, cy, ox, oy, 4, is16f);
            float r = c.z;
            float g = c.y;
            float b = c.x;
            if (zgamma > 1.0f)
            {
                r = pow(r > 0.0f ? r : 0.0f, zgamma);
                g = pow(g > 0.0f ? g : 0.0f, zgamma);
                b = pow(b > 0.0f ? b : 0.0f, zgamma);
            }
            accR += wgt * r * c.w;
            accG += wgt * g * c.w;
            accB += wgt * b * c.w;
            accA += wgt * c.w;
            accW += wgt;
        }
        if (accW <= 0.0f || accA <= 1e-9f) return S0;
        float r = accR / accA;
        float g = accG / accA;
        float b = accB / accA;
        if (zgamma > 1.0f)
        {
            float ig2 = 1.0f / zgamma;
            r = pow(r, ig2);
            g = pow(g, ig2);
            b = pow(b, ig2);
        }
        float tf = R < 1.0f ? R : 1.0f;
        float ba = accA / accW;
        float oa = S0.w + (ba - S0.w) * tf;
        float inv = oa > 1e-9f ? 1.0f / oa : 0.0f;
        o.z = (S0.z * S0.w + (r * ba - S0.z * S0.w) * tf) * inv;
        o.y = (S0.y * S0.w + (g * ba - S0.y * S0.w) * tf) * inv;
        o.x = (S0.x * S0.w + (b * ba - S0.x * S0.w) * tf) * inv;
        o.w = oa;
        return o;
    }
    if (mode == 13)
    {
        float4 p = MrdRlAt(hp, pitch, bd, is16f, x, y);
        float m0 = matteLuma ? MrdReliefHeight(p) : p.w;
        float span = hi0 - lo0 > 1e-4f ? hi0 - lo0 : 1e-4f;
        float m = MrdRlClamp01((m0 - lo0) / span);
        if (matteInvert) m = 1.0f - m;
        if (showMatte)
        {
            o.z = m;
            o.y = m;
            o.x = m;
            o.w = 1.0f;
            return o;
        }
        o.z = S0.z;
        o.y = S0.y;
        o.x = S0.x;
        o.w = matteMultiply ? S0.w * m : m;
        return o;
    }
    if (mode == 14)
    {
        float4 p = MrdRlAt(hp, pitch, bd, is16f, x, y);
        float d = MrdRlClamp01(MrdRlStraight(MrdReliefHeight(p), p.w));
        if (depthInvert) d = 1.0f - d;
        float t = 0.0f;
        if (fogKind == 2)
        {
            float z = d - fogNear > 0.0f ? d - fogNear : 0.0f;
            t = 1.0f - exp(-fogDensity * z);
        }
        else
        {
            float span = fogFar - fogNear > 1e-4f ? fogFar - fogNear : 1e-4f;
            t = MrdRlClamp01((d - fogNear) / span);
        }
        t = t * fogAmount;
        o.z = S0.z + (ir - S0.z) * t;
        o.y = S0.y + (ig - S0.y) * t;
        o.x = S0.x + (ib - S0.x) * t;
        o.w = S0.w;
        return o;
    }
    if (mode == 12)
    {
        float gx0 = gx * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x + 1, y)) -
                          MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x - 1, y)));
        float gy0 = gy * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y + 1)) -
                          MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y - 1)));
        float m0 = sqrt(gx0 * gx0 + gy0 * gy0);
        float v = 0.0f;
        float cr = ir;
        float cg = ig;
        float cb = ib;
        if (edgeKind == 1)
        {
            float mx = gx * (MrdRlMag(hp, pitch, bd, is16f, x + 1, y, gx, gy) -
                             MrdRlMag(hp, pitch, bd, is16f, x - 1, y, gx, gy));
            float my = gy * (MrdRlMag(hp, pitch, bd, is16f, x, y + 1, gx, gy) -
                             MrdRlMag(hp, pitch, bd, is16f, x, y - 1, gx, gy));
            v = sqrt(mx * mx + my * my) * 10.0f;
        }
        else if (edgeKind == 2)
        {
            float dd = gx0 * -sn0 + gy0 * cs0;
            float c = (dd < 0.0f ? -dd : dd) / (m0 > 1e-12f ? m0 : 1e-12f);
            v = m0 * pow(c, edgePow);
        }
        else
        {
            v = m0;
            float h = atan2(gy0, gx0) * 0.15915494309189535f + hue;
            cr = 0.5f + 0.5f * cos(6.28318530717958647692f * h);
            cg = 0.5f + 0.5f * cos(6.28318530717958647692f * (h - 0.33333333f));
            cb = 0.5f + 0.5f * cos(6.28318530717958647692f * (h - 0.66666667f));
        }
        v = v * edgeGain;
        if (edgeAdd)
        {
            o.z = S0.z + v * cr;
            o.y = S0.y + v * cg;
            o.x = S0.x + v * cb;
            o.w = S0.w;
            return o;
        }
        o.z = v * cr;
        o.y = v * cg;
        o.x = v * cb;
        o.w = S0.w;
        return o;
    }
    if (mode == 8)
    {
        float4 p = MrdRlAt(hp, pitch, bd, is16f, x, y);
        float d = MrdRlClamp01(1.0f - MrdRlStraight(MrdReliefHeight(p), p.w));
        float keep = 1.0f;
        int nl = screens < 1 ? 1 : (screens > 4 ? 4 : screens);
        for (int k = 0; k < nl; ++k)
        {
            float cs = k == 0 ? cs0 : (k == 1 ? cs1 : (k == 2 ? cs2 : cs3));
            float sn = k == 0 ? sn0 : (k == 1 ? sn1 : (k == 2 ? sn2 : sn3));
            float lo = k == 0 ? lo0 : (k == 1 ? lo1 : (k == 2 ? lo2 : lo3));
            float hi = k == 0 ? hi0 : (k == 1 ? hi1 : (k == 2 ? hi2 : hi3));
            float q = (-lx * sn + ly * cs) / cell;
            float n = floor(q + 0.5f);
            float f = q - n;
            if (strokeLen > 0.0f)
            {
                unsigned int un = (unsigned int)(int)n;
                unsigned int uk = (unsigned int)k;
                float s = lx * cs + ly * sn;
                float m = floor((s + MrdHash01(un, uk, salt) * strokeLen) / strokeLen);
                f = f - (MrdHash01(un, (unsigned int)(int)m, salt ^ (0x68E31DA4u + uk)) - 0.5f) * jitter;
            }
            float span = hi - lo > 1e-4f ? hi - lo : 1e-4f;
            float w = MrdRlClamp01((d - lo) / span) * lw;
            keep = keep * (1.0f - MrdRlBand(f < 0.0f ? -f : f, 0.5f * w, 0.5f * e));
        }
        keep = keep * (1.0f - MrdRlEdge(hp, pitch, bd, is16f, x, y, gx, gy, edgeGain, edgeThr, edgeSoft));
        float cov = 1.0f - keep;
        o.z = pr + (ir - pr) * cov;
        o.y = pg + (ig - pg) * cov;
        o.x = pb + (ib - pb) * cov;
        o.w = S0.w;
        return o;
    }
    if (mode == 9)
    {
        float4 p = MrdRlAt(hp, pitch, bd, is16f, x, y);
        float inv = p.w > 1e-6f ? 1.0f / p.w : 0.0f;
        float c[3] = {p.z * inv, p.y * inv, p.x * inv};
        if (levels >= 2)
        {
            float L = (float)(levels - 1);
            for (int i = 0; i < 3; ++i)
            {
                float v = MrdRlClamp01(c[i]) * L;
                float fl = floor(v);
                c[i] = (fl + MrdRlSmooth(0.5f - 0.5f * posterSoft, 0.5f + 0.5f * posterSoft, v - fl)) / L;
            }
        }
        float ec = MrdRlEdge(hp, pitch, bd, is16f, x, y, gx, gy, edgeGain, edgeThr, edgeSoft);
        o.z = c[0] + (ir - c[0]) * ec;
        o.y = c[1] + (ig - c[1]) * ec;
        o.x = c[2] + (ib - c[2]) * ec;
        o.w = S0.w;
        return o;
    }
    if (mode == 5)
    {
        float4 c = MrdRlScreen(lx, ly, cell, cs0, sn0);
        float4 p = MrdRlSample(hp, pitch, pw, ph, bd, is16f, x, y, c.z, c.w);
        float d = MrdRlClamp01(1.0f - MrdRlStraight(MrdReliefHeight(p), p.w));
        float cov = MrdRlDot(c.x, c.y, d, e);
        o.z = pr + (ir - pr) * cov;
        o.y = pg + (ig - pg) * cov;
        o.x = pb + (ib - pb) * cov;
        o.w = S0.w;
        return o;
    }
    int ns = screens < 0 ? -screens : screens;
    float cov[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int k = 0; k < ns; ++k)
    {
        float cs = k == 0 ? cs0 : (k == 1 ? cs1 : (k == 2 ? cs2 : cs3));
        float sn = k == 0 ? sn0 : (k == 1 ? sn1 : (k == 2 ? sn2 : sn3));
        float4 c = MrdRlScreen(lx, ly, cell, cs, sn);
        float4 p = MrdRlSample(hp, pitch, pw, ph, bd, is16f, x, y, c.z, c.w);
        float R = MrdRlClamp01(MrdRlStraight(p.z, p.w));
        float G = MrdRlClamp01(MrdRlStraight(p.y, p.w));
        float B = MrdRlClamp01(MrdRlStraight(p.x, p.w));
        float d = 0.0f;
        if (screens < 0)
        {
            d = k == 0 ? R : (k == 1 ? G : B);
        }
        else
        {
            float kk = 1.0f - R;
            kk = kk < 1.0f - G ? kk : 1.0f - G;
            kk = kk < 1.0f - B ? kk : 1.0f - B;
            if (ns < 4) kk = 0.0f;
            d = k == 0 ? 1.0f - R - kk : (k == 1 ? 1.0f - G - kk : (k == 2 ? 1.0f - B - kk : kk));
        }
        cov[k] = MrdRlDot(c.x, c.y, d, e);
    }
    if (screens < 0)
    {
        o.z = cov[0];
        o.y = cov[1];
        o.x = cov[2];
        o.w = S0.w;
        return o;
    }
    float kw = 1.0f - cov[3];
    o.z = pr * (1.0f - cov[0]) * kw;
    o.y = pg * (1.0f - cov[1]) * kw;
    o.x = pb * (1.0f - cov[2]) * kw;
    o.w = S0.w;
    return o;
}

/* Relief composite for dst (x, y). */
GF_DEVICE_FUNCTION float4 MrdReliefCompositePixel(
    GF_PTR_READ_ONLY(float4) hp, int pitch, int bd, GF_PTR_READ_ONLY(float4) src, int srcPitch,
    int srcW, int srcH, bool is16f, int x, int y, int offX, int offY, int mode, int gray, float gx,
    float gy, float lx, float ly, float lz, float hx, float hy, float hz, float ambient, float ks,
    float shin, float specFlat, float sr, float sg, float sb, float disp, float kr, float kg,
    float kb, int samples)
{
    float sx = gx * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x + 1, y)) -
                     MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x - 1, y)));
    float sy = gy * (MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y + 1)) -
                     MrdReliefHeight(MrdRlAt(hp, pitch, bd, is16f, x, y - 1)));
    float inv = 1.0f / sqrt(1.0f + sx * sx + sy * sy);
    float nx = -sx * inv;
    float ny = -sy * inv;
    float nz = inv;
    float ndl = nx * lx + ny * ly + nz * lz;
    float lam = (ndl > 0.0f ? ndl : 0.0f) / (lz > 0.05f ? lz : 0.05f);
    float shade = ambient + (1.0f - ambient) * lam;
    float spec = 0.0f;
    if (mode == 2 || mode == 4)
    {
        float ndh = nx * hx + ny * hy + nz * hz;
        float sp = pow(ndh > 0.0f ? ndh : 0.0f, shin) - specFlat;
        spec = ks * (sp > 0.0f ? sp : 0.0f) / (1.0f - specFlat > 1e-6f ? 1.0f - specFlat : 1e-6f);
    }
    int cx = x + offX;
    int cy = y + offY;
    float4 S0 = MrdGTap(src, srcPitch, srcW, srcH, cx, cy, 4, is16f);
    float4 S = S0;
    if (mode == 3)
    {
        S = MrdGSampleRel(src, srcPitch, srcW, srcH, cx, cy, disp * nx, disp * ny, 4, is16f);
    }
    else if (mode == 4)
    {
        float dr = disp * kr;
        float dg = disp * kg;
        float db = disp * kb;
        float4 R = MrdGSampleRel(src, srcPitch, srcW, srcH, cx, cy, dr * nx, dr * ny, 4, is16f);
        float4 G = MrdGSampleRel(src, srcPitch, srcW, srcH, cx, cy, dg * nx, dg * ny, 4, is16f);
        float4 B = MrdGSampleRel(src, srcPitch, srcW, srcH, cx, cy, db * nx, db * ny, 4, is16f);
        S.z = R.z;
        S.y = G.y;
        S.x = B.x;
        S.w = G.w;
    }
    else if (mode == 10)
    {
        float db = disp * kb;
        float dr = disp * kr;
        float4 B = MrdGSampleRel(src, srcPitch, srcW, srcH, cx, cy, db * nx, db * ny, 4, is16f);
        float4 R = MrdGSampleRel(src, srcPitch, srcW, srcH, cx, cy, dr * nx, dr * ny, 4, is16f);
        float yy = 0.2126f * S0.z + 0.7152f * S0.y + 0.0722f * S0.x;
        float cb = (B.x - (0.2126f * B.z + 0.7152f * B.y + 0.0722f * B.x)) / 1.8556f;
        float cr = (R.z - (0.2126f * R.z + 0.7152f * R.y + 0.0722f * R.x)) / 1.5748f;
        float rr = yy + 1.5748f * cr;
        float bb = yy + 1.8556f * cb;
        S.z = rr;
        S.y = (yy - 0.2126f * rr - 0.0722f * bb) / 0.7152f;
        S.x = bb;
        S.w = S0.w;
    }
    else if (mode == 11)
    {
        int ns = samples < 2 ? 2 : samples;
        float pr = 0.0f;
        float pg = 0.0f;
        float pb = 0.0f;
        float pa = 0.0f;
        for (int i = 0; i < ns; ++i)
        {
            float t = ((float)i / (float)(ns - 1) * 2.0f - 1.0f) * disp;
            float4 c = MrdGSampleRel(src, srcPitch, srcW, srcH, cx, cy, t * nx, t * ny, 4, is16f);
            pr += c.z * c.w;
            pg += c.y * c.w;
            pb += c.x * c.w;
            pa += c.w;
        }
        float inv = pa > 1e-9f ? 1.0f / pa : 0.0f;
        S.z = pr * inv;
        S.y = pg * inv;
        S.x = pb * inv;
        S.w = pa / (float)ns;
    }
    float4 o;
    if (gray)
    {
        float v = 0.5f * shade + spec;
        o.z = v;
        o.y = v;
        o.x = v;
        o.w = S0.w;
        return o;
    }
    o.z = S.z * shade + spec * sr;
    o.y = S.y * shade + spec * sg;
    o.x = S.x * shade + spec * sb;
    o.w = S.w;
    return o;
}

/* Values — MUST match mrd::MrdReliefHValues / MrdReliefVValues / MrdReliefCValues. */
#define MRD_RELIEFH_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW))((int)(inSrcH)) \
    ((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY))((int)(inRadius))((float)(inWidth)) \
    ((float)(inRange))((int)(inLensNoise))((float)(inLx0))((float)(inLy0))((float)(inInvDsx)) \
    ((float)(inInvDsy))((float)(inNoiseCell))((int)(inNoiseSalt))((int)(inNoiseOct))((float)(inNoiseEvo))((int)(inPlaneHold))

#define MRD_RELIEFV_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inDstW))((int)(inDstH)) \
    ((int)(inRadius))((float)(inWidth))((float)(inRange))

#define MRD_RELIEFC_VALUES \
    ((int)(inHPitch))((int)(inHW))((int)(inHH))((int)(inBd))((int)(inSrcPitch))((int)(inDstPitch)) \
    ((int)(in16f))((int)(inSrcW))((int)(inSrcH))((int)(inDstW))((int)(inDstH))((int)(inOffX)) \
    ((int)(inOffY))((int)(inMode))((int)(inGray))((float)(inGx))((float)(inGy))((float)(inLx)) \
    ((float)(inLy))((float)(inLz))((float)(inHx))((float)(inHy))((float)(inHz)) \
    ((float)(inAmbient))((float)(inKs))((float)(inShin))((float)(inSpecFlat))((float)(inSr)) \
    ((float)(inSg))((float)(inSb))((float)(inDisp))((float)(inKr))((float)(inKg))((float)(inKb))((int)(inSamples))((float)(inLayerX0)) \
    ((float)(inLayerY0))((float)(inCell))((float)(inCs0))((float)(inCs1))((float)(inCs2)) \
    ((float)(inCs3))((float)(inSn0))((float)(inSn1))((float)(inSn2))((float)(inSn3)) \
    ((int)(inScreens))((float)(inIr))((float)(inIg))((float)(inIb))((float)(inPr))((float)(inPg)) \
    ((float)(inPb))((float)(inRingX))((float)(inRingY))((float)(inLo0))((float)(inLo1)) \
    ((float)(inLo2))((float)(inLo3))((float)(inHi0))((float)(inHi1))((float)(inHi2))((float)(inHi3)) \
    ((float)(inLw))((float)(inStrokeLen))((float)(inJitter))((int)(inSalt))((float)(inEdgeGain)) \
    ((float)(inEdgeThr))((float)(inEdgeSoft))((int)(inLevels))((float)(inPosterSoft)) \
    ((int)(inEdgeKind))((float)(inEdgePow))((float)(inHue))((int)(inEdgeAdd))((int)(inMatteLuma)) \
    ((int)(inMatteInvert))((int)(inMatteMultiply))((int)(inShowMatte))((int)(inFogKind)) \
    ((int)(inDepthInvert))((float)(inFogNear))((float)(inFogFar))((float)(inFogDensity)) \
    ((float)(inFogAmount))((int)(inZkind))((int)(inZblades))((int)(inZshow))((float)(inZfocus)) \
    ((float)(inZdof))((float)(inZrange))((float)(inZmax))((float)(inZrot))((float)(inZgamma)) \
    ((float)(inAmtL))((float)(inAmtC))((float)(inSkinCb))((float)(inSkinCr))((float)(inSkinRange)) \
    ((float)(inBright))((float)(inWarmth))((int)(inNlights))((float)(inL0x))((float)(inL0y))((float)(inL0z)) \
    ((float)(inL1x))((float)(inL1y))((float)(inL1z))((float)(inC0r))((float)(inC0g))((float)(inC0b)) \
    ((float)(inC1r))((float)(inC1g))((float)(inC1b))((float)(inLfall))

#endif  /* MRD_RELIEF_DEVICE_H */
