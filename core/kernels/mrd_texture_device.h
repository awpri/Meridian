/* Shared GPU mirror of the procedural texture engine (mrd/texture.h,
** core/src/texture.cpp). Statement-for-statement, same order; change both
** together. Include after mrd_noise_device.h. BGRA: .x b .y g .z r .w a. */
#ifndef MRD_TEXTURE_DEVICE_H
#define MRD_TEXTURE_DEVICE_H

GF_DEVICE_FUNCTION float MrdTc01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

GF_DEVICE_FUNCTION float MrdTSmooth(float e0, float e1, float x)
{
    if (e1 <= e0) return x < e0 ? 0.0f : 1.0f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

GF_DEVICE_FUNCTION float MrdEvoNoise01(float fx, float fy, float cell, unsigned int salt, float z)
{
    float zf = floor(z);
    float t0 = z - zf;
    float t = t0 * t0 * (3.0f - 2.0f * t0);
    unsigned int zi = (unsigned int)(int)zf;
    float a = MrdValueNoise01(fx, fy, cell, salt + zi * 0x632BE5ABu);
    float b = MrdValueNoise01(fx, fy, cell, salt + (zi + 1u) * 0x632BE5ABu);
    return a + (b - a) * t;
}

GF_DEVICE_FUNCTION float MrdEvoFbm01(float fx, float fy, float cell, unsigned int salt, int octaves,
                                     float z)
{
    float sum = 0.0f;
    float amp = 1.0f;
    float norm = 0.0f;
    float c = cell;
    for (int i = 0; i < octaves; ++i)
    {
        sum += MrdEvoNoise01(fx, fy, c, salt + (unsigned int)i * 0x9E3779B9u,
                             z * (1.0f + 0.5f * (float)i)) * amp;
        norm += amp;
        amp *= 0.5f;
        c *= 0.5f;
    }
    return sum / norm;
}

/* Worley F1/F2 with rotated jitter (mirrors TexWorley); returns (F1, F2). */
GF_DEVICE_FUNCTION float2 MrdTexWorley(float fx, float fy, float cell, unsigned int salt, float cs,
                                       float sn, float jit)
{
    float lx = fx / cell;
    float ly = fy / cell;
    int x0 = (int)floor(lx);
    int y0 = (int)floor(ly);
    float d1 = 1e9f;
    float d2 = 1e9f;
    for (int j = -1; j <= 1; ++j)
    {
        for (int i = -1; i <= 1; ++i)
        {
            int cx = x0 + i;
            int cy = y0 + j;
            float jx = (MrdHash01((unsigned int)cx, (unsigned int)cy, salt) - 0.5f) * jit;
            float jy = (MrdHash01((unsigned int)cx, (unsigned int)cy, salt ^ 0x51ED2701u) - 0.5f) * jit;
            float px = (float)cx + 0.5f + cs * jx - sn * jy;
            float py = (float)cy + 0.5f + sn * jx + cs * jy;
            float dx = px - lx;
            float dy = py - ly;
            float d = sqrt(dx * dx + dy * dy);
            if (d < d1)
            {
                d2 = d1;
                d1 = d;
            }
            else if (d < d2)
            {
                d2 = d;
            }
        }
    }
    float2 o;
    o.x = d1;
    o.y = d2;
    return o;
}

/* Mirrors mrd::TextureEval; returns rgb in .xyz (r, g, b order!), coverage
** in .w. srcLuma = the source pixel's Rec.709 luma. */
GF_DEVICE_FUNCTION float4 MrdTextureEval(float lx, float ly, float invDsx, float invDsy, int kind,
                                         float cell, int octaves, float shx, float shy, float evo,
                                         unsigned int salt, float k0, float k1, float k2, float k3,
                                         float k4, float k5, float k6, float k7, float k8,
                                         float k9, float k10, float k11, float srcLuma)
{
    float kTwoPi = 6.28318530717958647692f;
    float k[12] = {k0, k1, k2, k3, k4, k5, k6, k7, k8, k9, k10, k11};
    float fx0 = lx * invDsx;
    float fy0 = ly * invDsy;
    float x = fx0 - shx;
    float y = fy0 - shy;
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float cov = 1.0f;
    float c = cell;
    unsigned int s = salt;
    if (kind == 1)
    {
        float v = (MrdEvoFbm01(x, y, c, s, octaves, evo) - 0.5f) * k[0] + 0.5f + k[1];
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 2)
    {
        r = (MrdEvoFbm01(x, y, c, s, octaves, evo) - 0.5f) * k[0] + 0.5f;
        g = (MrdEvoFbm01(x, y, c, s ^ 0x2C1B3C6Du, octaves, evo) - 0.5f) * k[0] + 0.5f;
        b = (MrdEvoFbm01(x, y, c, s ^ 0x297A2D39u, octaves, evo) - 0.5f) * k[0] + 0.5f;
    }
    else if (kind == 3)
    {
        float v = (MrdEvoFbm01(x, y, c, s, octaves, evo) - 0.5f) * k[0] + 0.5f;
        float cc = c * k[2];
        float cr = MrdTc01(0.5f + (MrdEvoFbm01(x, y, cc, s ^ 0x2C1B3C6Du, 2, evo) - 0.5f) * k[3]);
        float cg = MrdTc01(0.5f + (MrdEvoFbm01(x, y, cc, s ^ 0x297A2D39u, 2, evo) - 0.5f) * k[3]);
        float cb = MrdTc01(0.5f + (MrdEvoFbm01(x, y, cc, s ^ 0x68E31DA4u, 2, evo) - 0.5f) * k[3]);
        r = v * cr * 2.0f;
        g = v * cg * 2.0f;
        b = v * cb * 2.0f;
    }
    else if (kind == 4 || kind == 8 || kind == 9 || kind == 10)
    {
        float wx = MrdEvoFbm01(x, y, c * 1.5f, s ^ 0x27220A95u, 2, evo) - 0.5f;
        float wy = MrdEvoFbm01(x, y, c * 1.5f, s ^ 0x68E31DA4u, 2, evo) - 0.5f;
        float n = MrdEvoFbm01(x + k[2] * wx * c, y + k[2] * wy * c, c, s, octaves, evo);
        float v;
        if (kind == 9)
        {
            float t = n * k[3];
            float f = t - floor(t);
            float u = 2.0f * f - 1.0f;
            v = 1.0f - (u < 0.0f ? -u : u);
        }
        else if (kind == 10)
        {
            float u = 2.0f * n - 1.0f;
            float line = 1.0f - (u < 0.0f ? -u : u);
            v = pow(line < 0.0f ? 0.0f : line, k[3]);
        }
        else
        {
            v = (n - 0.5f) * k[0] + 0.5f;
        }
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 5)
    {
        float dx = x - k[0];
        float dy = y - k[1];
        float rr = sqrt(dx * dx + dy * dy);
        float t = 1.0f - rr * k[2];
        t = t < 0.0f ? 0.0f : t;
        float th = k[3] * t * t;
        float cs = cos(th);
        float sn = sin(th);
        float qx = k[0] + cs * dx - sn * dy;
        float qy = k[1] + sn * dx + cs * dy;
        float v = (MrdEvoFbm01(qx, qy, c, s, octaves, evo) - 0.5f) * k[4] + 0.5f;
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 6)
    {
        float w = k[6] * lx + k[7] * ly + k[8];
        r = 0.5f;
        g = 0.5f;
        b = 0.5f;
        if (w > 1e-6f)
        {
            float px = (k[0] * lx + k[1] * ly + k[2]) / w - shx;
            float py = (k[3] * lx + k[4] * ly + k[5]) / w - shy;
            float n = (MrdEvoFbm01(px, py, c, s, octaves, evo) - 0.5f) * k[10] + 0.5f;
            float fade = MrdTc01(w * k[9]);
            float v = 0.5f + (n - 0.5f) * fade;
            r = v;
            g = v;
            b = v;
        }
    }
    else if (kind == 7)
    {
        float wx = MrdEvoFbm01(x, y, c * 2.0f, s ^ 0x27220A95u, 2, evo) - 0.5f;
        float wy = MrdEvoFbm01(x, y, c * 2.0f, s ^ 0x68E31DA4u, 2, evo) - 0.5f;
        float qx = x + k[2] * wx * c;
        float qy = y + k[2] * wy * c;
        float sum = 0.0f;
        float amp = 1.0f;
        float norm = 0.0f;
        float cc = c;
        for (int i = 0; i < octaves; ++i)
        {
            float n = MrdEvoNoise01(qx, qy, cc, s + (unsigned int)i * 0x9E3779B9u,
                                    evo * (1.0f + 0.5f * (float)i));
            float u = 2.0f * n - 1.0f;
            float rg = 1.0f - (u < 0.0f ? -u : u);
            sum += rg * rg * amp;
            norm += amp;
            amp *= 0.5f;
            cc *= 0.5f;
        }
        float v = (sum / norm - 0.5f) * k[0] + 0.5f;
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 11 || kind == 12)
    {
        float e = c * 0.0625f;
        float h = MrdEvoFbm01(x, y, c, s, octaves, evo);
        float gx = MrdEvoFbm01(x + e, y, c, s, octaves, evo) - MrdEvoFbm01(x - e, y, c, s, octaves, evo);
        float gy = MrdEvoFbm01(x, y + e, c, s, octaves, evo) - MrdEvoFbm01(x, y - e, c, s, octaves, evo);
        if (kind == 11)
        {
            float sh = MrdTc01(0.5f + k[2] * (gx * k[0] + gy * k[1]));
            float v = sh * (0.6f + 0.4f * h);
            r = v;
            g = v;
            b = v;
        }
        else
        {
            float nx = -gx * k[3];
            float ny = -gy * k[3];
            float inv = 1.0f / sqrt(nx * nx + ny * ny + 1.0f);
            float ndl = (nx * k[0] + ny * k[1] + k[2]) * inv;
            float dif = ndl < 0.0f ? 0.0f : ndl;
            float hz = k[2] + 1.0f;
            float hl = 1.0f / sqrt(k[0] * k[0] + k[1] * k[1] + hz * hz);
            float ndh = (nx * k[0] + ny * k[1] + hz) * inv * hl;
            ndh = ndh < 0.0f ? 0.0f : ndh;
            float spec = pow(ndh, k[4]) * k[5];
            float base = h;
            r = base * dif + spec;
            g = base * dif + spec;
            b = base * dif + spec;
        }
    }
    else if (kind == 13)
    {
        float wx = MrdEvoFbm01(x, y, c * 2.0f, s ^ 0x27220A95u, 2, evo) - 0.5f;
        float wy = MrdEvoFbm01(x, y, c * 2.0f, s ^ 0x68E31DA4u, 2, evo) - 0.5f;
        float2 f = MrdTexWorley(x + k[2] * wx * c, y + k[2] * wy * c, c, s, 1.0f, 0.0f, 1.0f);
        float v = 1.0f - MrdTSmooth(k[3] - k[4], k[3] + k[4], f.x);
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 14)
    {
        float2 f = MrdTexWorley(x, y, c, s, k[0], k[1], k[2]);
        float v;
        if (k[3] < 1.5f)
        {
            v = 1.0f - f.x;
        }
        else if (k[3] < 2.5f)
        {
            v = MrdTc01((f.y - f.x) * 2.0f);
        }
        else
        {
            v = f.y * 0.8f;
        }
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 15)
    {
        float f = kTwoPi / c;
        float ph = evo * kTwoPi;
        float dx = x - k[0];
        float dy = y - k[1];
        float rr = sqrt(dx * dx + dy * dy);
        float v = 0.5f + 0.125f * (sin(x * f + ph) +
                                   sin(y * f * 1.3f + ph * 1.3f) +
                                   sin((x + y) * f * 0.7f + ph * 0.7f) +
                                   sin(rr * f * 1.7f - ph * 1.7f));
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 16)
    {
        float f = kTwoPi / c;
        float ax = x - k[0];
        float ay = y - k[1];
        float bx = x - k[2];
        float by = y - k[3];
        float r1 = sqrt(ax * ax + ay * ay);
        float r2 = sqrt(bx * bx + by * by);
        float v = 0.5f + 0.25f * (cos(r1 * f - evo * kTwoPi) +
                                  cos(r2 * f * k[4] - k[5]));
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 17)
    {
        float dx = x - k[0];
        float dy = y - k[1];
        float rr = sqrt(dx * dx + dy * dy) / c;
        float ch[3];
        for (int i = 0; i < 3; ++i)
        {
            float th = k[2] * (float)i * rr;
            float sc = 1.0f + k[3] * (float)i;
            float cs = cos(th) / sc;
            float sn = sin(th) / sc;
            float qx = k[0] + cs * dx - sn * dy;
            float qy = k[1] + sn * dx + cs * dy;
            ch[i] = (MrdEvoFbm01(qx, qy, c, s, octaves, evo) - 0.5f) * k[4] + 0.5f;
        }
        r = ch[0];
        g = ch[1];
        b = ch[2];
    }
    else if (kind == 18)
    {
        float ring[3];
        for (int j = 0; j < 3; ++j)
        {
            float2 f = MrdTexWorley(x, y, c * k[2 + j], s + (unsigned int)j * 0x3C6EF372u, 1.0f,
                                    0.0f, 1.0f);
            float rad = k[5] * (1.0f + 0.25f * sin(kTwoPi * (evo + (float)j / 3.0f)));
            float d = f.x - rad;
            ring[j] = 1.0f - MrdTSmooth(0.0f, k[6], d < 0.0f ? -d : d);
        }
        r = ring[0];
        g = ring[1];
        b = ring[2];
    }
    else if (kind == 19)
    {
        float aa = c * 0.02f;
        float v = 0.0f;
        float var = 0.0f;
        int shape = (int)(k[2] + 0.5f);
        if (shape == 2 || shape == 3)
        {
            float h = shape == 2 ? c * 0.8660254f : c * 0.70710678f;
            int fam = shape == 2 ? 3 : 2;
            float dmin = 1e9f;
            float id0 = 0.0f;
            float id1 = 0.0f;
            for (int i = 0; i < fam; ++i)
            {
                float nx;
                float ny;
                if (shape == 2)
                {
                    nx = i == 0 ? 0.0f : (i == 1 ? 0.8660254f : -0.8660254f);
                    ny = i == 0 ? 1.0f : 0.5f;
                }
                else
                {
                    nx = 0.70710678f;
                    ny = i == 0 ? 0.70710678f : -0.70710678f;
                }
                float u = (x * nx + y * ny) / h;
                float fu = u - floor(u);
                float dd = (fu < 0.5f ? fu : 1.0f - fu) * h;
                dmin = dd < dmin ? dd : dmin;
                if (i == 0) id0 = floor(u);
                if (i == 1) id1 = floor(u);
            }
            float gw = k[4] * c * 0.25f;
            v = MrdTSmooth(gw, gw + aa, dmin);
            var = MrdHash01((unsigned int)(int)id0, (unsigned int)(int)id1, s);
        }
        else
        {
            float bf = y / (c * 0.8660254f);
            float af = (x - bf * c * 0.5f) / c;
            float a0 = floor(af);
            float b0 = floor(bf);
            float best = 1e30f;
            float ccx = 0.0f;
            float ccy = 0.0f;
            float la0 = 0.0f;
            float lb0 = 0.0f;
            for (int j = 0; j < 2; ++j)
            {
                for (int i = 0; i < 2; ++i)
                {
                    float la = a0 + (float)i;
                    float lb = b0 + (float)j;
                    float px = la * c + lb * c * 0.5f;
                    float py = lb * c * 0.8660254f;
                    float ex = x - px;
                    float ey = y - py;
                    float d2 = ex * ex + ey * ey;
                    if (d2 < best)
                    {
                        best = d2;
                        ccx = px;
                        ccy = py;
                        la0 = la;
                        lb0 = lb;
                    }
                }
            }
            float qx = x - ccx;
            float qy = y - ccy;
            float ax = qx < 0.0f ? -qx : qx;
            float p1 = 0.5f * qx + 0.8660254f * qy;
            float p2 = 0.5f * qx - 0.8660254f * qy;
            float a1 = p1 < 0.0f ? -p1 : p1;
            float a2 = p2 < 0.0f ? -p2 : p2;
            float d = ax > a1 ? (ax > a2 ? ax : a2) : (a1 > a2 ? a1 : a2);
            float rq = sqrt(qx * qx + qy * qy);
            if (shape == 4)
            {
                float th = atan2(qy, qx);
                d = d * (1.0f + k[3] * 0.5f * cos(6.0f * th));
            }
            else
            {
                d = d + (rq - d) * k[3];
            }
            float edge = 0.5f * c * (1.0f - k[4]);
            v = 1.0f - MrdTSmooth(edge - aa, edge, d);
            var = MrdHash01((unsigned int)(int)la0, (unsigned int)(int)lb0, s);
        }
        v = v * (1.0f - k[5] * var);
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 20)
    {
        float px = x / c;
        float py = y / c;
        float row = floor(py + 0.5f);
        float col = floor(px + 0.5f);
        float hp = 0.5f + 0.5f * cos(kTwoPi * py);
        float vp = 0.5f + 0.5f * cos(kTwoPi * px);
        float nh = MrdEvoFbm01(x, row * c * 7.31f, c * k[3], s, octaves, evo + k[4]);
        float nv = MrdEvoFbm01(col * c * 7.31f, y, c * k[3], s ^ 0x5851F42Du, octaves, evo + k[5]);
        float par = row + col - 2.0f * floor((row + col) * 0.5f);
        float hs = hp * (0.6f + 0.4f * nh);
        float vs = vp * (0.6f + 0.4f * nv);
        float v = par < 0.5f ? (hs > vs * 0.55f ? hs : vs * 0.55f)
                             : (vs > hs * 0.55f ? vs : hs * 0.55f);
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 21)
    {
        float ang = MrdEvoFbm01(x, y, c * 2.0f, s ^ 0x27220A95u, 2, evo) * kTwoPi * 2.0f;
        float sx = cos(ang) * k[2];
        float sy = sin(ang) * k[2];
        float acc = 0.0f;
        for (int i = -4; i <= 4; ++i)
        {
            float qx = x + sx * (float)i;
            float qy = y + sy * (float)i;
            acc += MrdHash01((unsigned int)(int)floor(qx / k[3]),
                             (unsigned int)(int)floor(qy / k[3]), s ^ 0x68E31DA4u);
        }
        float streak = acc / 9.0f;
        float base = (MrdEvoFbm01(x, y, c, s, octaves, evo) - 0.5f) * k[4] + 0.5f;
        float v = base * (0.65f + 0.7f * (streak - 0.5f));
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 22)
    {
        float2 f = MrdTexWorley(x, y, c, s, 1.0f, 0.0f, 1.0f);
        float blob = 1.0f - MrdTSmooth(k[3] - k[4], k[3] + k[4], f.x);
        float v = srcLuma * k[2] + blob * k[5];
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 23)
    {
        float u = (x * k[0] + y * k[1]) / c;
        float st = 0.5f + 0.5f * sin(kTwoPi * u);
        float v = srcLuma * k[2] + st * k[3];
        r = v;
        g = v;
        b = v;
    }
    else if (kind == 24)
    {
        float w = k[6] * lx + k[7] * ly + k[8];
        r = 1.0f;
        g = 1.0f;
        b = 1.0f;
        if (w <= 1e-6f)
        {
            cov = 0.0f;
        }
        else
        {
            float pu = (k[0] * lx + k[1] * ly + k[2]) / w - shx;
            float pv = (k[3] * lx + k[4] * ly + k[5]) / w - shy;
            float fu = pu / c - floor(pu / c);
            float fv = pv / c - floor(pv / c);
            float du = (fu < 0.5f ? fu : 1.0f - fu) * c;
            float dv = (fv < 0.5f ? fv : 1.0f - fv) * c;
            float dm = du < dv ? du : dv;
            float hw = k[10] * c * 0.5f;
            cov = (1.0f - MrdTSmooth(hw, hw + c * 0.02f, dm)) * MrdTc01(w * k[9]);
        }
    }
    else if (kind == 25)
    {
        float dx = x - k[0];
        float dy = y - k[1];
        float rr = sqrt(dx * dx + dy * dy);
        float th = atan2(dy, dx) + k[7] + k[6] * rr / k[2];
        float lobe = 0.5f + 0.5f * cos(k[3] * th);
        float rs = k[2] * (1.0f - k[4] * (1.0f - pow(lobe, k[5])));
        float d = rr - rs;
        if (k[9] > 0.0f)
        {
            float ad = d < 0.0f ? -d : d;
            cov = 1.0f - MrdTSmooth(k[9] * 0.5f - k[8], k[9] * 0.5f + k[8], ad);
        }
        else
        {
            cov = 1.0f - MrdTSmooth(-k[8], k[8], d);
        }
        r = 1.0f;
        g = 1.0f;
        b = 1.0f;
    }
    float4 o;
    o.x = r;
    o.y = g;
    o.z = b;
    o.w = cov;
    return o;
}

/* Colorize + composite (mirrors mrd::TexturePixel). px is BGRA; returns BGRA. */
GF_DEVICE_FUNCTION float4 MrdTexturePixel(float4 px, float4 t, int colorMode, float c0r,
                                          float c0g, float c0b, float c1r, float c1g, float c1b,
                                          float psyCycles, float psyPhase, int blend,
                                          float opacity, int fill)
{
    float kTwoPi = 6.28318530717958647692f;
    float tr = t.x;
    float tg = t.y;
    float tb = t.z;
    if (colorMode >= 2)
    {
        float v = 0.2126f * tr + 0.7152f * tg + 0.0722f * tb;
        if (colorMode == 2)
        {
            tr = v;
            tg = v;
            tb = v;
        }
        else if (colorMode == 3)
        {
            float u = MrdTc01(v);
            tr = c0r + (c1r - c0r) * u;
            tg = c0g + (c1g - c0g) * u;
            tb = c0b + (c1b - c0b) * u;
        }
        else
        {
            float ph = v * psyCycles + psyPhase;
            tr = 0.5f + 0.5f * cos(kTwoPi * ph);
            tg = 0.5f + 0.5f * cos(kTwoPi * (ph + 0.33333333f));
            tb = 0.5f + 0.5f * cos(kTwoPi * (ph + 0.66666667f));
        }
    }
    float r = px.z;
    float g = px.y;
    float b = px.x;
    float al = px.w;
    float orr = tr;
    float og = tg;
    float ob = tb;
    float oa = al;
    if (blend == 2)
    {
        orr = r * tr;
        og = g * tg;
        ob = b * tb;
    }
    else if (blend == 3)
    {
        orr = 1.0f - (1.0f - r) * (1.0f - tr);
        og = 1.0f - (1.0f - g) * (1.0f - tg);
        ob = 1.0f - (1.0f - b) * (1.0f - tb);
    }
    else if (blend == 4)
    {
        orr = r + tr;
        og = g + tg;
        ob = b + tb;
    }
    else if (blend == 5)
    {
        orr = r < 0.5f ? 2.0f * r * tr : 1.0f - 2.0f * (1.0f - r) * (1.0f - tr);
        og = g < 0.5f ? 2.0f * g * tg : 1.0f - 2.0f * (1.0f - g) * (1.0f - tg);
        ob = b < 0.5f ? 2.0f * b * tb : 1.0f - 2.0f * (1.0f - b) * (1.0f - tb);
    }
    else if (fill)
    {
        oa = 1.0f;
    }
    float op = opacity * t.w;
    r = r + (orr - r) * op;
    g = g + (og - g) * op;
    b = b + (ob - b) * op;
    al = al + (oa - al) * op;
    float4 o;
    o.x = b;
    o.y = g;
    o.z = r;
    o.w = al;
    return o;
}

#define MRD_TEXTURE_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inDstW))((int)(inDstH)) \
    ((int)(inOffX))((int)(inOffY))((float)(inLayerX0))((float)(inLayerY0)) \
    ((float)(inInvDsx))((float)(inInvDsy))((int)(inKind))((float)(inCell))((int)(inOctaves)) \
    ((float)(inShx))((float)(inShy))((float)(inEvo))((int)(inSalt)) \
    ((float)(inK0))((float)(inK1))((float)(inK2))((float)(inK3))((float)(inK4))((float)(inK5)) \
    ((float)(inK6))((float)(inK7))((float)(inK8))((float)(inK9))((float)(inK10))((float)(inK11)) \
    ((int)(inColorMode))((float)(inC0r))((float)(inC0g))((float)(inC0b))((float)(inC1r)) \
    ((float)(inC1g))((float)(inC1b))((float)(inPsyCycles))((float)(inPsyPhase))((int)(inBlend)) \
    ((float)(inOpacity))((int)(inFill))

#endif  /* MRD_TEXTURE_DEVICE_H */
