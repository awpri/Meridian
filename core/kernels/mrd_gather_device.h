/* Shared GPU mirror of the gather-filter engine (mrd/gather.h,
** core/src/gather.cpp). Statement-for-statement, same order; change both
** together. Include after mrd_noise_device.h and mrd_warp_device.h.
** BGRA: .x b .y g .z r .w a. The median is an exact radix select on
** order-preserving float keys (the CPU's nth_element picks the same value). */
#ifndef MRD_GATHER_DEVICE_H
#define MRD_GATHER_DEVICE_H

#if GF_DEVICE_TARGET_METAL
    #define MRD_F2U(x) as_type<unsigned int>(x)
    #define MRD_U2F(x) as_type<float>(x)
#elif GF_DEVICE_TARGET_CUDA
    #define MRD_F2U(x) __float_as_uint(x)
    #define MRD_U2F(x) __uint_as_float(x)
#elif GF_DEVICE_TARGET_HLSL
    #define MRD_F2U(x) asuint(x)
    #define MRD_U2F(x) asfloat(x)
#else
    #define MRD_F2U(x) as_uint(x)
    #define MRD_U2F(x) as_float(x)
#endif

GF_DEVICE_FUNCTION unsigned int MrdGatherKey(float f)
{
    unsigned int u = MRD_F2U(f);
    return (u & 0x80000000u) ? ~u : (u | 0x80000000u);
}

GF_DEVICE_FUNCTION float MrdGatherUnkey(unsigned int k)
{
    unsigned int u = (k & 0x80000000u) ? (k & 0x7FFFFFFFu) : ~k;
    return MRD_U2F(u);
}

GF_DEVICE_FUNCTION float MrdGatherBlurWeight(int k, float width, int filter)
{
    float ak = (float)(k < 0 ? -k : k);
    if (filter == 1)
    {
        float sigma = width * 0.5f > 1e-3f ? width * 0.5f : 1e-3f;
        float t = ak / sigma;
        return exp(-0.5f * t * t);
    }
    if (filter == 2)
    {
        float w = 1.0f - ak / (0.5f * width + 1.0f);
        return w > 0.0f ? w : 0.0f;
    }
    float w = 0.5f * width - ak + 1.0f;
    return w < 0.0f ? 0.0f : (w > 1.0f ? 1.0f : w);
}

/* Integer tap with the warp edge policy (1 transparent, 4 hold). */
GF_DEVICE_FUNCTION float4 MrdGTap(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, int ix,
                                  int iy, int edge, bool is16f)
{
    int tx = MrdWarpTap(ix, w, edge);
    int ty = MrdWarpTap(iy, h, edge);
    float4 z;
    z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 0.0f;
    if (tx < 0 || ty < 0) return z;
    return ReadFloat4(img, ty * pitch + tx, is16f);
}

GF_DEVICE_FUNCTION float MrdGAbs(float v) { return v < 0.0f ? -v : v; }

GF_DEVICE_FUNCTION float MrdGKnee(float c, float thr, float soft)
{
    if (soft <= 0.0f) return c > thr ? c - thr : 0.0f;
    float lo = thr - soft;
    if (c <= lo) return 0.0f;
    if (c >= thr + soft) return c - thr;
    float d = c - lo;
    return d * d / (4.0f * soft);
}

GF_DEVICE_FUNCTION float MrdGSmooth(float e0, float e1, float x)
{
    if (e1 <= e0) return x < e0 ? 0.0f : 1.0f;
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

GF_DEVICE_FUNCTION float MrdGLuma(float4 c) { return 0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x; }

GF_DEVICE_FUNCTION float MrdGPow8(float x)
{
    float x2 = x * x;
    float x4 = x2 * x2;
    return x4 * x4;
}

GF_DEVICE_FUNCTION float MrdGRoot8(float x) { return sqrt(sqrt(sqrt(x))); }

/* Lightning noise (mirrors ZNoise / ZFbm / ZapSeg). MrdGZapSeg returns
** .x distance, .y bolt parameter g (1e30 beyond reach). */
GF_DEVICE_FUNCTION float MrdGZNoise(float x, float tau, unsigned int salt)
{
    float xi = floor(x);
    float f = x - xi;
    float ti = floor(tau);
    float g = tau - ti;
    float gs = g * g * (3.0f - 2.0f * g);
    unsigned int i0 = (unsigned int)(int)xi;
    unsigned int k0 = (unsigned int)(int)ti;
    float a0 = MrdHash01(i0, k0, salt);
    float a1 = MrdHash01(i0 + 1u, k0, salt);
    float b0 = MrdHash01(i0, k0 + 1u, salt);
    float b1 = MrdHash01(i0 + 1u, k0 + 1u, salt);
    float av = a0 + (a1 - a0) * f;
    float bv = b0 + (b1 - b0) * f;
    return 2.0f * (av + (bv - av) * gs) - 1.0f;
}

GF_DEVICE_FUNCTION float MrdGZFbm(float x, float tau, unsigned int salt, int oct, float gain)
{
    float s = 0.0f;
    float amp = 1.0f;
    float norm = 0.0f;
    float fx = x;
    for (int o = 0; o < oct; ++o)
    {
        s += amp * MrdGZNoise(fx, tau * (1.0f + (float)o), salt + (unsigned int)o * 0x85EBCA6Bu);
        norm += amp;
        amp *= gain;
        fx *= 2.0f;
    }
    return s / norm;
}

GF_DEVICE_FUNCTION float2 MrdGZapSeg(float px, float py, float ox, float oy, float ux, float uy, float L,
                                     float g0, float gl, float amp, float cell, float k0, float tau,
                                     unsigned int salt, int oct, float gain, int pin, float reach)
{
    float2 r;
    r.x = 1e30f;
    r.y = 0.0f;
    float rx = px - ox;
    float ry = py - oy;
    float s = rx * ux + ry * uy;
    float q = rx * -uy + ry * ux;
    if (q > reach || q < -reach || s < -reach || s > L + reach) return r;
    float sc = s < 0.0f ? 0.0f : (s > L ? L : s);
    float g = (g0 + sc) / gl;
    float env = pin == 1 ? g : 4.0f * g * (1.0f - g);
    env = sqrt(env < 0.0f ? 0.0f : (env > 1.0f ? 1.0f : env));
    float D = amp * env * MrdGZFbm(k0 + (g0 + sc) / cell, tau, salt, oct, gain);
    float g2 = (g0 + sc + 1.0f) / gl;
    float env2 = pin == 1 ? g2 : 4.0f * g2 * (1.0f - g2);
    env2 = sqrt(env2 < 0.0f ? 0.0f : (env2 > 1.0f ? 1.0f : env2));
    float D2 = amp * env2 * MrdGZFbm(k0 + (g0 + sc + 1.0f) / cell, tau, salt, oct, gain);
    float sl = D2 - D;
    float dl = fabs(q - D) / sqrt(1.0f + sl * sl);
    float dg = s < 0.0f ? -s : (s > L ? s - L : 0.0f);
    r.x = sqrt(dl * dl + dg * dg);
    r.y = g;
    return r;
}

/* Pixel-sort key (mirrors GSortKey): 0 luma, 1 hue, 2 saturation, 3 max. */
GF_DEVICE_FUNCTION float MrdGSortKey(float4 c, int kind)
{
    float mx = c.z > c.y ? (c.z > c.x ? c.z : c.x) : (c.y > c.x ? c.y : c.x);
    float mn = c.z < c.y ? (c.z < c.x ? c.z : c.x) : (c.y < c.x ? c.y : c.x);
    if (kind == 3) return mx;
    if (kind == 2) return mx > 1e-6f ? (mx - mn) / mx : 0.0f;
    if (kind == 1)
    {
        float d = mx - mn;
        if (d <= 1e-6f) return 0.0f;
        float hh;
        if (mx == c.z) hh = (c.y - c.x) / d;
        else if (mx == c.y) hh = (c.x - c.z) / d + 2.0f;
        else hh = (c.z - c.y) / d + 4.0f;
        hh = hh / 6.0f;
        return hh < 0.0f ? hh + 1.0f : hh;
    }
    return 0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x;
}

/* Dust / hair specks (mirrors GDust): .x coverage .y color hash .z tone hash. */
GF_DEVICE_FUNCTION float4 MrdGDust(float fx, float fy, float cell, float density, float size, float hairs,
                                   float hairLen, float dx, float dy, float flick, float flickPhase, float aa,
                                   unsigned int salt)
{
    float kTau = 6.28318530717958647692f;
    float cov = 0.0f;
    float ch = 0.0f;
    float tone = 0.0f;
    for (int L = 0; L < 3; ++L)
    {
        float sc = L == 0 ? 0.6f : (L == 1 ? 1.0f : 1.6f);
        float dr = L == 0 ? 0.4f : (L == 1 ? 1.0f : 1.8f);
        float C = cell * sc;
        float qx = fx - dx * dr;
        float qy = fy - dy * dr;
        float gx = floor(qx / C);
        float gy = floor(qy / C);
        unsigned int sl = salt ^ ((unsigned int)L * 0x9E3779B9u);
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i)
            {
                unsigned int ux = (unsigned int)(int)(gx + (float)i);
                unsigned int uy = (unsigned int)(int)(gy + (float)j);
                if (MrdHash01(ux, uy, sl) >= density) continue;
                float px = (gx + (float)i + MrdHash01(ux, uy, sl ^ 0x2C1B3C6Du)) * C;
                float py = (gy + (float)j + MrdHash01(ux, uy, sl ^ 0x297A2D39u)) * C;
                float b = 1.0f - flick +
                          flick * (0.5f + 0.5f * sin(kTau * (flickPhase * (0.5f + MrdHash01(ux, uy, sl ^ 0x1B873593u)) +
                                                              MrdHash01(ux, uy, sl ^ 0x7FEB352Du))));
                float r = size * sc * (0.4f + 0.6f * MrdHash01(ux, uy, sl ^ 0x5851F42Du));
                float ex = qx - px;
                float ey = qy - py;
                float c = 0.0f;
                if (MrdHash01(ux, uy, sl ^ 0x68E31DA4u) < hairs)
                {
                    float th = kTau * MrdHash01(ux, uy, sl ^ 0x27220A95u);
                    float h2 = 0.5f * hairLen * sc * (0.5f + 0.5f * MrdHash01(ux, uy, sl ^ 0x3C6EF372u));
                    float cs = cos(th);
                    float sn = sin(th);
                    float al = ex * cs + ey * sn;
                    al = al < -h2 ? -h2 : (al > h2 ? h2 : al);
                    float ox = ex - al * cs;
                    float oy = ey - al * sn;
                    float w = r * 0.25f;
                    c = 1.0f - MrdGSmooth(w * 0.5f, w + aa, sqrt(ox * ox + oy * oy));
                }
                else
                {
                    c = 1.0f - MrdGSmooth(r * 0.5f, r + aa, sqrt(ex * ex + ey * ey));
                }
                c = c * b;
                if (c > cov)
                {
                    cov = c;
                    ch = MrdHash01(ux, uy, sl ^ 0x85EBCA6Bu);
                    tone = MrdHash01(ux, uy, sl ^ 0xC2B2AE35u);
                }
            }
    }
    float4 o;
    o.x = cov;
    o.y = ch;
    o.z = tone;
    o.w = 0.0f;
    return o;
}

/* Rounded-rect hole column coverage (mirrors GSprocket). */
GF_DEVICE_FUNCTION float MrdGSprocket(float fx, float fy, float hx, float w, float h, float pitch, float rad,
                                      float off, float aa)
{
    float ly = fy + off;
    ly = ly - pitch * floor(ly / pitch) - 0.5f * pitch;
    float qx = MrdGAbs(fx - hx) - (0.5f * w - rad);
    float qy = MrdGAbs(ly) - (0.5f * h - rad);
    float mx = qx > 0.0f ? qx : 0.0f;
    float my = qy > 0.0f ? qy : 0.0f;
    float in = qx > qy ? qx : qy;
    float sdf = sqrt(mx * mx + my * my) + (in < 0.0f ? in : 0.0f) - rad;
    return 1.0f - MrdGSmooth(-0.5f * aa, 0.5f * aa, sdf);
}

/* Light over a straight source (mirrors GLightOver); BGRA in/out. */
GF_DEVICE_FUNCTION float4 MrdGLightOver(float4 S, float gr, float gg, float gb, int only)
{
    float4 s = S;
    if (only)
    {
        s.x = 0.0f; s.y = 0.0f; s.z = 0.0f; s.w = 0.0f;
    }
    float ga = gr > gg ? gr : gg;
    ga = ga > gb ? ga : gb;
    ga = ga > 1.0f ? 1.0f : (ga < 0.0f ? 0.0f : ga);
    float oa = s.w + ga * (1.0f - s.w);
    float inv = 1.0f / (oa > 1e-6f ? oa : 1e-6f);
    float4 o;
    o.z = (s.z * s.w + gr) * inv;
    o.y = (s.y * s.w + gg) * inv;
    o.x = (s.x * s.w + gb) * inv;
    o.w = oa;
    return o;
}

/* Premultiplied bilinear at pixel (bx, by)'s center + (ox, oy) (mirrors
** GSampleRel: origin-independent split, ROI-exact). */
GF_DEVICE_FUNCTION float4 MrdGSampleRel(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h,
                                        int bx, int by, float ox, float oy, int edge, bool is16f)
{
    float x0f = floor(ox);
    float y0f = floor(oy);
    float tx = ox - x0f;
    float ty = oy - y0f;
    int x0 = bx + (int)x0f;
    int y0 = by + (int)y0f;
    if (tx == 0.0f && ty == 0.0f) return MrdGTap(img, pitch, w, h, x0, y0, edge, is16f);
    float pr = 0.0f;
    float pg = 0.0f;
    float pb = 0.0f;
    float pa = 0.0f;
    for (int j = 0; j < 2; ++j)
    {
        int iy = MrdWarpTap(y0 + j, h, edge);
        float wy = j == 0 ? 1.0f - ty : ty;
        for (int i = 0; i < 2; ++i)
        {
            int ix = MrdWarpTap(x0 + i, w, edge);
            if (ix < 0 || iy < 0) continue;
            float wx = i == 0 ? 1.0f - tx : tx;
            float4 c = ReadFloat4(img, iy * pitch + ix, is16f);
            float wa = wx * wy * c.w;
            pr += c.z * wa;
            pg += c.y * wa;
            pb += c.x * wa;
            pa += wa;
        }
    }
    float4 o;
    o.x = 0.0f; o.y = 0.0f; o.z = 0.0f; o.w = 0.0f;
    if (pa <= 1e-9f) return o;
    float inv = 1.0f / pa;
    o.x = pb * inv; o.y = pg * inv; o.z = pr * inv; o.w = pa;
    return o;
}

/* Op 26 (sparkles) for dst pixel (x, y), src index (cx, cy): mirrors
** mrd::SparklePixel. With hasMatte each sparkle is weighted by the matte
** (index (mx, my) at this pixel) at its center; without, mat is ignored. */
GF_DEVICE_FUNCTION float4 MrdSparklePixel(GF_PTR_READ_ONLY(float4) src, int pitch, int w, int h,
                                          GF_PTR_READ_ONLY(float4) mat, int mPitch, int mW, int mH,
                                          int hasMatte, int mchan, int mx, int my, bool is16f, int x, int y,
                                          int cx, int cy, float layerX0, float layerY0, float invDsx,
                                          float invDsy, int edge, int i0, unsigned int salt, float p0,
                                          float p1, float p2, float p3, float p4, float p5, float p6,
                                          float p7, float p8, float p9, float p10, float p11, float p12,
                                          float p13, float p14, float p15)
{
    float kTau = 6.28318530717958647692f;
    float fx = (layerX0 + (float)x + 0.5f) * invDsx;
    float fy = (layerY0 + (float)y + 0.5f) * invDsy;
    float C = p0;
    float gx = floor(fx / C);
    float gy = floor(fy / C);
    int np = i0 > 4 ? 8 : 4;
    float fr = 0.0f;
    float fg = 0.0f;
    float fb = 0.0f;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
        {
            unsigned int ux = (unsigned int)(int)(gx + (float)i);
            unsigned int uy = (unsigned int)(int)(gy + (float)j);
            if (MrdHash01(ux, uy, salt) >= p1) continue;
            float bx = (gx + (float)i + MrdHash01(ux, uy, salt ^ 0x2C1B3C6Du)) * C;
            float by = (gy + (float)j + MrdHash01(ux, uy, salt ^ 0x297A2D39u)) * C;
            float tw = sin(kTau * (p5 + MrdHash01(ux, uy, salt ^ 0x1B873593u)));
            float b = pow(tw > 0.0f ? tw : 0.0f, p6) * p4;
            if (b <= 0.0f) continue;
            float L = p2 * (0.5f + 0.5f * MrdHash01(ux, uy, salt ^ 0x5851F42Du));
            float ex = fx - bx;
            float ey = fy - by;
            float cw = p3 * p15;
            float reach = L + 5.0f * cw;
            if (ex * ex + ey * ey > reach * reach) continue;
            if (p13 > 0.0f)
            {
                float4 sc = MrdGSampleRel(src, pitch, w, h, cx, cy, (bx - fx) / invDsx, (by - fy) / invDsy, edge,
                                          is16f);
                b = b * MrdGSmooth(p13 - 0.1f, p13 + 0.1f, MrdGLuma(sc));
                if (b <= 0.0f) continue;
            }
            if (hasMatte)
            {
                float4 mc = MrdGSampleRel(mat, mPitch, mW, mH, mx, my, (bx - fx) / invDsx, (by - fy) / invDsy,
                                          1, is16f);
                float mk = mchan == 2 ? mc.w : (0.2126f * mc.z + 0.7152f * mc.y + 0.0722f * mc.x) * mc.w;
                mk = mk < 0.0f ? 0.0f : (mk > 1.0f ? 1.0f : mk);
                b = b * mk;
                if (b <= 0.0f) continue;
            }
            float v = exp(-(ex * ex + ey * ey) / (2.0f * cw * cw));
            for (int k = 0; k < np; ++k)
            {
                float th = p10 + (float)k * kTau / (float)np;
                float along = ex * cos(th) + ey * sin(th);
                if (along <= 0.0f) continue;
                float across = -ex * sin(th) + ey * cos(th);
                float fall = 1.0f - along / L;
                if (fall <= 0.0f) continue;
                float wd = p3 * fall;
                v += fall * fall * exp(-(across * across) / (2.0f * wd * wd + 1e-6f));
            }
            float cr = p7;
            float cg = p8;
            float cb = p9;
            if (p11 > 0.5f)
            {
                float hh = MrdHash01(ux, uy, salt ^ 0x68E31DA4u);
                cr = 1.0f - p12 + p12 * (0.5f + 0.5f * cos(kTau * hh));
                cg = 1.0f - p12 + p12 * (0.5f + 0.5f * cos(kTau * (hh - 0.33333333f)));
                cb = 1.0f - p12 + p12 * (0.5f + 0.5f * cos(kTau * (hh - 0.66666667f)));
            }
            fr += v * b * cr;
            fg += v * b * cg;
            fb += v * b * cb;
        }
    return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), fr, fg, fb, p14 > 0.5f ? 1 : 0);
}

GF_DEVICE_FUNCTION float4 MrdGatherPixel(GF_PTR_READ_ONLY(float4) src, int pitch, int w, int h,
                                         bool is16f, int x, int y, int offX, int offY,
                                         float layerX0, float layerY0, float invDsx,
                                         float invDsy, int edge, int op, int i0, int i1, int i2,
                                         int i3, unsigned int salt, float p0, float p1, float p2,
                                         float p3, float p4, float p5, float p6, float p7,
                                         float p8, float p9, float p10, float p11, float p12,
                                         float p13, float p14, float p15, float p16, float p17,
                                         float p18, float p19, float p20, float p21, float p22,
                                         float p23, float p24, float p25, float p26, float p27,
                                         float p28, float p29, float p30, float p31)
{
    float p[32] = {p0,  p1,  p2,  p3,  p4,  p5,  p6,  p7,  p8,  p9,  p10,
                   p11, p12, p13, p14, p15, p16, p17, p18, p19, p20, p21,
                   p22, p23, p24, p25, p26, p27, p28, p29, p30, p31};
    int cx = x + offX;
    int cy = y + offY;
    float4 o;
    if (op == 1)
    {
        int R = i1;
        int filt = i0;
        float nr = 0.0f;
        float ng = 0.0f;
        float nb = 0.0f;
        float dr = 0.0f;
        float dg = 0.0f;
        float db = 0.0f;
        float na = 0.0f;
        float wa = 0.0f;
        for (int k = -R; k <= R; ++k)
        {
            float4 c = MrdGSampleRel(src, pitch, w, h, cx, cy, (float)k * p[0],
                                     (float)k * p[1], edge, is16f);
            float wr = MrdGatherBlurWeight(k, p[2], filt);
            float wg = MrdGatherBlurWeight(k, p[3], filt);
            float wb = MrdGatherBlurWeight(k, p[4], filt);
            float wl = MrdGatherBlurWeight(k, p[5], filt);
            nr += wr * c.w * c.z;
            dr += wr * c.w;
            ng += wg * c.w * c.y;
            dg += wg * c.w;
            nb += wb * c.w * c.x;
            db += wb * c.w;
            na += wl * c.w;
            wa += wl;
        }
        o.z = dr > 1e-9f ? nr / dr : 0.0f;
        o.y = dg > 1e-9f ? ng / dg : 0.0f;
        o.x = db > 1e-9f ? nb / db : 0.0f;
        o.w = wa > 0.0f ? na / wa : 0.0f;
        return o;
    }
    if (op == 2)
    {
        int n = i0 < 1 ? 1 : i0;
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float sx0 = layerX0 - (float)offX;
        float sy0 = layerY0 - (float)offY;
        float pr = 0.0f;
        float pg = 0.0f;
        float pb = 0.0f;
        float pa = 0.0f;
        for (int s = 0; s < n; ++s)
        {
            float t = n > 1 ? (float)s / (float)(n - 1) : 0.5f;
            float sc = p[2] + (p[3] - p[2]) * t;
            float rot = p[4] + (p[5] - p[4]) * t;
            float shx = p[6] + (p[8] - p[6]) * t;
            float shy = p[7] + (p[9] - p[7]) * t;
            float cs = cos(rot);
            float sn = sin(rot);
            float ux = lx - p[0] - shx;
            float uy = ly - p[1] - shy;
            float qx = p[0] + (cs * ux + sn * uy) / sc;
            float qy = p[1] + (cs * uy - sn * ux) / sc;
            float4 c = MrdWarpSample(src, pitch, w, h, qx - sx0, qy - sy0, edge, is16f);
            pr += c.z * c.w;
            pg += c.y * c.w;
            pb += c.x * c.w;
            pa += c.w;
        }
        float inv = pa > 1e-9f ? 1.0f / pa : 0.0f;
        o.z = pr * inv;
        o.y = pg * inv;
        o.x = pb * inv;
        o.w = pa / (float)n;
        return o;
    }
    if (op == 3)
    {
        int R = i0;
        int n = 0;
        for (int j = -R; j <= R; ++j)
        {
            for (int i = -R; i <= R; ++i)
            {
                if (i1 && i * i + j * j > R * R + R) continue;
                ++n;
            }
        }
        int kth = n / 2;
        unsigned int ar = 0u;
        unsigned int ag = 0u;
        unsigned int ab = 0u;
        unsigned int aa = 0u;
        for (int bit = 31; bit >= 0; --bit)
        {
            unsigned int m = (1u << (unsigned int)bit) - 1u;
            unsigned int tr = ar | m;
            unsigned int tg = ag | m;
            unsigned int tb = ab | m;
            unsigned int ta = aa | m;
            int nr = 0;
            int ng = 0;
            int nb = 0;
            int na = 0;
            for (int j = -R; j <= R; ++j)
            {
                for (int i = -R; i <= R; ++i)
                {
                    if (i1 && i * i + j * j > R * R + R) continue;
                    float4 c = MrdGTap(src, pitch, w, h, cx + i, cy + j, edge, is16f);
                    nr += MrdGatherKey(c.z) <= tr ? 1 : 0;
                    ng += MrdGatherKey(c.y) <= tg ? 1 : 0;
                    nb += MrdGatherKey(c.x) <= tb ? 1 : 0;
                    na += MrdGatherKey(c.w) <= ta ? 1 : 0;
                }
            }
            unsigned int b = 1u << (unsigned int)bit;
            if (nr <= kth) ar |= b;
            if (ng <= kth) ag |= b;
            if (nb <= kth) ab |= b;
            if (na <= kth) aa |= b;
        }
        float4 c0 = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        o.z = MrdGatherUnkey(ar);
        o.y = MrdGatherUnkey(ag);
        o.x = MrdGatherUnkey(ab);
        o.w = i2 ? MrdGatherUnkey(aa) : c0.w;
        return o;
    }
    if (op == 4)
    {
        float sr = 0.0f;
        float sg = 0.0f;
        float sb = 0.0f;
        float sa = 0.0f;
        for (int j = 0; j < 5; ++j)
        {
            for (int i = 0; i < 5; ++i)
            {
                float wt = p[j * 5 + i];
                if (wt == 0.0f) continue;
                float4 c = MrdGTap(src, pitch, w, h, cx + i - 2, cy + j - 2, edge, is16f);
                if (i0 == 2)
                {
                    sr += wt * c.z * c.w;
                    sg += wt * c.y * c.w;
                    sb += wt * c.x * c.w;
                    sa += wt * c.w;
                }
                else
                {
                    sr += wt * c.z;
                    sg += wt * c.y;
                    sb += wt * c.x;
                }
            }
        }
        float r;
        float g;
        float b;
        float al;
        if (i0 == 2)
        {
            float A = sa * p[25];
            float inv = A > 1e-6f ? p[25] / A : 0.0f;
            r = sr * inv;
            g = sg * inv;
            b = sb * inv;
            al = A < 0.0f ? 0.0f : A;
        }
        else
        {
            r = sr * p[25];
            g = sg * p[25];
            b = sb * p[25];
            al = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f).w;
        }
        r += p[26];
        g += p[26];
        b += p[26];
        if (i1)
        {
            r = MrdGAbs(r);
            g = MrdGAbs(g);
            b = MrdGAbs(b);
        }
        o.z = r;
        o.y = g;
        o.x = b;
        o.w = al;
        return o;
    }
    if (op == 5)
    {
        int R = i0;
        float4 c0 = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float nr = 0.0f;
        float ng = 0.0f;
        float nb = 0.0f;
        float den = 0.0f;
        float ws = 0.0f;
        for (int j = -R; j <= R; ++j)
        {
            for (int i = -R; i <= R; ++i)
            {
                int d2s = i * i + j * j;
                if (d2s > R * R + R) continue;
                float4 c = MrdGTap(src, pitch, w, h, cx + i, cy + j, edge, is16f);
                float er = c.z - c0.z;
                float eg = c.y - c0.y;
                float eb = c.x - c0.x;
                float ea = c.w - c0.w;
                float wt = exp(-(float)d2s * p[0] - (er * er + eg * eg + eb * eb + ea * ea) * p[1]);
                float wa = wt * c.w;
                nr += wa * c.z;
                ng += wa * c.y;
                nb += wa * c.x;
                den += wa;
                ws += wt;
            }
        }
        float inv = den > 1e-9f ? 1.0f / den : 0.0f;
        o.z = nr * inv;
        o.y = ng * inv;
        o.x = nb * inv;
        o.w = den / ws;
        return o;
    }
    if (op == 6)
    {
        int R = i0 < 1 ? 1 : i0;
        float4 c0 = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float g = 0.0f;
        for (int q = 0; q < 4; ++q)
        {
            int ox = q == 0 ? 1 : (q == 1 ? -1 : 0);
            int oy = q == 2 ? 1 : (q == 3 ? -1 : 0);
            float4 nb = MrdGTap(src, pitch, w, h, cx + ox, cy + oy, edge, is16f);
            g = fmax(g, fmax(MrdGAbs(nb.z - c0.z), fmax(MrdGAbs(nb.y - c0.y), MrdGAbs(nb.x - c0.x))));
        }
        bool isEdge = g > p[1];
        if (i1 == 2)
        {
            float v = isEdge ? 1.0f : 0.0f;
            o.x = v;
            o.y = v;
            o.z = v;
            o.w = 1.0f;
            return o;
        }
        unsigned int ux = (unsigned int)(int)floor((layerX0 + (float)x + 0.5f) * invDsx);
        unsigned int uy = (unsigned int)(int)floor((layerY0 + (float)y + 0.5f) * invDsy);
        float h1 = MrdHash01(ux, uy, salt);
        float h2 = MrdHash01(ux, uy, salt ^ 0x68E31DA4u);
        float h3 = MrdHash01(ux, uy, salt ^ 0x2C1B3C6Du);
        int ox = (int)floor((2.0f * h1 - 1.0f) * (float)R + 0.5f);
        int oy = (int)floor((2.0f * h2 - 1.0f) * (float)R + 0.5f);
        if (ox == 0 && oy == 0) ox = 1;
        float4 r1 = MrdGTap(src, pitch, w, h, cx + ox, cy + oy, edge, is16f);
        float4 r2 = MrdGTap(src, pitch, w, h, cx - ox, cy - oy, edge, is16f);
        float4 r3 = MrdGTap(src, pitch, w, h, cx - oy, cy + ox, edge, is16f);
        float4 r4 = MrdGTap(src, pitch, w, h, cx + oy, cy - ox, edge, is16f);
        float diff = 0.0f;
        for (int q = 0; q < 4; ++q)
        {
            float4 rq = q == 0 ? r1 : (q == 1 ? r2 : (q == 2 ? r3 : r4));
            diff = fmax(diff, fmax(MrdGAbs(rq.z - c0.z), fmax(MrdGAbs(rq.y - c0.y), MrdGAbs(rq.x - c0.x))));
        }
        o = c0;
        if (!isEdge)
        {
            if (diff < p[0])
            {
                o.z = (r1.z + r2.z + r3.z + r4.z) * 0.25f;
                o.y = (r1.y + r2.y + r3.y + r4.y) * 0.25f;
                o.x = (r1.x + r2.x + r3.x + r4.x) * 0.25f;
            }
            float gr = (h3 - 0.5f) * p[2];
            o.z += gr;
            o.y += gr;
            o.x += gr;
        }
        return o;
    }
    if (op == 7)
    {
        int R = i0;
        int n = i1 < 3 ? 0 : (i1 > 12 ? 12 : i1);
        float nx[12];
        float ny[12];
        float kPi = 3.14159265358979324f;
        for (int k = 0; k < n; ++k)
        {
            float th = p[4] + ((float)k + 0.5f) * 2.0f * kPi / (float)n;
            nx[k] = cos(th);
            ny[k] = sin(th);
        }
        float invCos = n > 0 ? 1.0f / cos(kPi / (float)n) : 1.0f;
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float vx = (lx - p[12]) * p[14];
        float vy = (ly - p[13]) * p[14];
        float rmax = p[0] > p[1] ? p[0] : p[1];
        rmax = rmax > p[2] ? rmax : p[2];
        rmax = rmax > p[3] ? rmax : p[3];
        float num[3] = {0.0f, 0.0f, 0.0f};
        float den[3] = {0.0f, 0.0f, 0.0f};
        float na = 0.0f;
        float wa = 0.0f;
        for (int j = -R; j <= R; ++j)
        {
            for (int i = -R; i <= R; ++i)
            {
                float fi = (float)i;
                float fj = (float)j;
                float rr = sqrt(fi * fi + fj * fj);
                float M = rr;
                if (n > 0)
                {
                    float md = -1e30f;
                    for (int k = 0; k < n; ++k)
                    {
                        float d = fi * nx[k] + fj * ny[k];
                        md = d > md ? d : md;
                    }
                    float mp = md * invCos;
                    M = mp + (rr - mp) * p[5];
                }
                if (M > rmax + 1.0f) continue;
                float4 c = MrdGTap(src, pitch, w, h, cx + i, cy + j, edge, is16f);
                float wch[4];
                for (int ch = 0; ch < 4; ++ch)
                {
                    float Rc = p[ch];
                    float wc = Rc - M + 0.5f;
                    wc = wc < 0.0f ? 0.0f : (wc > 1.0f ? 1.0f : wc);
                    if (p[9] > 0.0f)
                    {
                        float wr = M - Rc * p[9] + 0.5f;
                        wr = wr < 0.0f ? 0.0f : (wr > 1.0f ? 1.0f : wr);
                        wc = wc * wr;
                    }
                    if (p[10] != 0.0f && Rc > 0.0f)
                    {
                        float q = M / Rc;
                        q = q > 1.0f ? 1.0f : q;
                        wc = wc * (1.0f + p[10] * q * q);
                    }
                    if (p[11] > 0.0f)
                    {
                        float ex = fi - vx * p[11] * Rc;
                        float ey = fj - vy * p[11] * Rc;
                        float wk = Rc - sqrt(ex * ex + ey * ey) + 0.5f;
                        wk = wk < 0.0f ? 0.0f : (wk > 1.0f ? 1.0f : wk);
                        wc = wc * wk;
                    }
                    wch[ch] = wc;
                }
                float cv[3] = {c.z, c.y, c.x};
                for (int ch = 0; ch < 3; ++ch)
                {
                    float v = cv[ch];
                    if (p[6] != 1.0f) v = v > 0.0f ? pow(v, p[6]) : 0.0f;
                    v = v + (v - p[7] > 0.0f ? (v - p[7]) * p[8] : 0.0f);
                    num[ch] += wch[ch] * c.w * v;
                    den[ch] += wch[ch] * c.w;
                }
                na += wch[3] * c.w;
                wa += wch[3];
            }
        }
        float oc[3];
        for (int ch = 0; ch < 3; ++ch)
        {
            float v = den[ch] > 1e-9f ? num[ch] / den[ch] : 0.0f;
            if (p[6] != 1.0f) v = v > 0.0f ? pow(v, 1.0f / p[6]) : 0.0f;
            oc[ch] = v;
        }
        o.z = oc[0];
        o.y = oc[1];
        o.x = oc[2];
        o.w = wa > 0.0f ? na / wa : 0.0f;
        return o;
    }
    if (op == 8)
    {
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
            float t = ((float)s + 0.5f) / (float)n * p[2];
            float qx = lx + (p[0] - lx) * t;
            float qy = ly + (p[1] - ly) * t;
            float wt = exp(-p[6] * t);
            if (i1 == 2)
            {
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
                float m = sqrt(gx * gx + gy * gy) * 0.25f * p[10] - p[3];
                m = m < 0.0f ? 0.0f : (m > 1.0f ? 1.0f : m);
                ar += wt * m;
                ag += wt * m;
                ab += wt * m;
            }
            else
            {
                float4 c = MrdWarpSample(src, pitch, w, h, qx - sx0, qy - sy0, 1, is16f);
                ar += wt * MrdGKnee(c.z, p[3], p[4]) * c.w;
                ag += wt * MrdGKnee(c.y, p[3], p[4]) * c.w;
                ab += wt * MrdGKnee(c.x, p[3], p[4]) * c.w;
            }
        }
        float k = p[5] / (float)n;
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), ar * k * p[7],
                             ag * k * p[8], ab * k * p[9], p[15] > 0.5f ? 1 : 0);
    }
    if (op == 9)
    {
        int nr = i0 < 1 ? 1 : (i0 > 16 ? 16 : i0);
        int m = i1 < 1 ? 1 : i1;
        float kTau = 6.28318530717958647692f;
        float ar = 0.0f;
        float ag = 0.0f;
        float ab = 0.0f;
        for (int r = 0; r < nr; ++r)
        {
            float th = p[1] + (float)r * kTau / (float)nr;
            float dx = cos(th) * p[0];
            float dy = sin(th) * p[0];
            float br = 0.0f;
            float bg = 0.0f;
            float bb = 0.0f;
            for (int s = 1; s <= m; ++s)
            {
                float u = (float)s / (float)m;
                float tw = 1.0f - u;
                float wt = tw > 0.0f ? pow(tw, p[5]) : 0.0f;
                float4 c = MrdGSampleRel(src, pitch, w, h, cx, cy, -dx * (float)s, -dy * (float)s,
                                         1, is16f);
                float hr = MrdGKnee(c.z, p[2], p[3]) * c.w;
                float hg = MrdGKnee(c.y, p[2], p[3]) * c.w;
                float hb = MrdGKnee(c.x, p[2], p[3]) * c.w;
                float cr;
                float cg;
                float cb;
                if (i3 == 2)
                {
                    float L = (0.2126f * hr + 0.7152f * hg + 0.0722f * hb) * wt;
                    float ph = u * p[9] + p[10];
                    cr = L * (0.5f + 0.5f * cos(kTau * ph));
                    cg = L * (0.5f + 0.5f * cos(kTau * (ph + 0.33333333f)));
                    cb = L * (0.5f + 0.5f * cos(kTau * (ph + 0.66666667f)));
                }
                else
                {
                    cr = wt * hr * p[6];
                    cg = wt * hg * p[7];
                    cb = wt * hb * p[8];
                }
                br += MrdGPow8(cr);
                bg += MrdGPow8(cg);
                bb += MrdGPow8(cb);
            }
            ar += MrdGRoot8(br);
            ag += MrdGRoot8(bg);
            ab += MrdGRoot8(bb);
        }
        float k = p[4];
        ar = ar * k;
        ag = ag * k;
        ab = ab * k;
        if (i2 > 0)
        {
            int hs = i2;
            float hr = 0.0f;
            float hg = 0.0f;
            float hb = 0.0f;
            for (int q = 0; q < hs; ++q)
            {
                float th = ((float)q + 0.5f) * kTau / (float)hs;
                float ux = cos(th);
                float uy = sin(th);
                for (int ch = 0; ch < 3; ++ch)
                {
                    float rad = p[11] * (ch == 0 ? 1.0f - p[13] : (ch == 1 ? 1.0f : 1.0f + p[13]));
                    float4 c = MrdGSampleRel(src, pitch, w, h, cx, cy, ux * rad, uy * rad, 1,
                                             is16f);
                    float cv = ch == 0 ? c.z : (ch == 1 ? c.y : c.x);
                    float hh = MrdGKnee(cv, p[2], p[3]) * c.w;
                    if (ch == 0) hr += MrdGPow8(hh);
                    if (ch == 1) hg += MrdGPow8(hh);
                    if (ch == 2) hb += MrdGPow8(hh);
                }
            }
            float hk = p[12] * p[4];
            ar += MrdGRoot8(hr) * hk;
            ag += MrdGRoot8(hg) * hk;
            ab += MrdGRoot8(hb) * hk;
        }
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), ar, ag, ab,
                             p[15] > 0.5f ? 1 : 0);
    }
    if (op == 10)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        float4 c = MrdGSampleRel(src, pitch, w, h, cx, cy, p[0], p[1], edge, is16f);
        c.z = c.z * p[2];
        c.y = c.y * p[2];
        c.x = c.x * p[2];
        if (p[22] > 0.0f)
        {
            float n1 = MrdValueNoise01(fx, fy, p[23], (unsigned int)i2);
            float n2 = MrdValueNoise01(fx, fy, p[23] * 0.37f, (unsigned int)i2 ^ 0x68E31DA4u);
            float m = MrdGSmooth(0.62f, 0.78f, n1 * 0.7f + n2 * 0.3f) * p[22];
            c.z = c.z * (1.0f + (0.82f - 1.0f) * m);
            c.y = c.y * (1.0f + (0.62f - 1.0f) * m);
            c.x = c.x * (1.0f + (0.42f - 1.0f) * m);
        }
        float target = p[5] > 0.0f ? 1.0f : 0.0f;
        for (int k = 0; k < i0 && k < 8; ++k)
        {
            float d = MrdGAbs(fx - p[6 + k]);
            if (d > p[4] * 2.0f) continue;
            float brk = MrdHash01((unsigned int)(int)floor(fy / 37.0f), (unsigned int)k, salt) > 0.25f ? 1.0f : 0.3f;
            float cov = (1.0f - MrdGSmooth(p[4] * 0.5f, p[4], d)) * brk * p[3];
            c.z = c.z + (target - c.z) * cov;
            c.y = c.y + (target - c.y) * cov;
            c.x = c.x + (target - c.x) * cov;
        }
        if (p[14] > 0.0f)
        {
            float cell = p[15] * 8.0f;
            float gx = floor(fx / cell);
            float gy = floor(fy / cell);
            float best = 0.0f;
            float light = 0.0f;
            for (int j = -1; j <= 1; ++j)
            {
                for (int i = -1; i <= 1; ++i)
                {
                    unsigned int ux = (unsigned int)(int)(gx + (float)i);
                    unsigned int uy = (unsigned int)(int)(gy + (float)j);
                    if (MrdHash01(ux, uy, salt) >= p[16]) continue;
                    float px = (gx + (float)i + MrdHash01(ux, uy, salt ^ 0x2C1B3C6Du)) * cell;
                    float py = (gy + (float)j + MrdHash01(ux, uy, salt ^ 0x297A2D39u)) * cell;
                    float rad = p[15] * (0.3f + 0.7f * MrdHash01(ux, uy, salt ^ 0x5851F42Du));
                    float ex = fx - px;
                    float ey = fy - py;
                    float cv = 1.0f - MrdGSmooth(rad * 0.6f, rad, sqrt(ex * ex + ey * ey));
                    if (cv > best)
                    {
                        best = cv;
                        light = MrdHash01(ux, uy, salt ^ 0x68E31DA4u) < p[17] ? 1.0f : 0.0f;
                    }
                }
            }
            float cov = best * p[14];
            c.z = c.z + (light - c.z) * cov;
            c.y = c.y + (light - c.y) * cov;
            c.x = c.x + (light - c.x) * cov;
        }
        for (int k = 0; k < i1 && k < 4; ++k)
        {
            unsigned int hk = (unsigned int)k;
            float hx = MrdHash01(hk, 1u, salt) * p[20];
            float hy = MrdHash01(hk, 2u, salt) * p[21];
            float hr = p[24] * (0.5f + MrdHash01(hk, 3u, salt));
            float a0 = MrdHash01(hk, 4u, salt) * 6.2831853f;
            float span = 0.6f + 1.2f * MrdHash01(hk, 5u, salt);
            float vx = fx - hx;
            float vy = fy - hy;
            float rr = sqrt(vx * vx + vy * vy);
            if (MrdGAbs(rr - hr) > p[19] * 2.0f) continue;
            float th = atan2(vy, vx) - a0;
            th = th - 6.2831853f * floor(th / 6.2831853f);
            if (th > span) continue;
            float cov = (1.0f - MrdGSmooth(p[19] * 0.4f, p[19], MrdGAbs(rr - hr))) * p[18];
            c.z = c.z * (1.0f - cov);
            c.y = c.y * (1.0f - cov);
            c.x = c.x * (1.0f - cov);
        }
        return c;
    }
    if (op == 11)
    {
        float ly = layerY0 + (float)y + 0.5f;
        float v = ly / p[12];
        float rq = ly / p[1];
        float r0 = floor(rq);
        float rt = rq - r0;
        float rs = rt * rt * (3.0f - 2.0f * rt);
        float h0 = MrdHash01((unsigned int)(int)r0, 7u, salt);
        float h1 = MrdHash01((unsigned int)(int)r0 + 1u, 7u, salt);
        float off = (2.0f * (h0 + (h1 - h0) * rs) - 1.0f) * p[0];
        float bd = MrdGAbs(v - p[2]);
        float band = 1.0f - MrdGSmooth(p[3] * 0.25f, p[3] * 0.5f, bd);
        unsigned int row = (unsigned int)(int)floor(ly);
        off = off + band * p[4] * p[0] * (2.0f * MrdHash01(row, 11u, salt) - 1.0f) * 4.0f;
        float hs0 = 1.0f - p[5];
        if (v > hs0 && p[5] > 0.0f) off = off + p[6] * (v - hs0) / p[5];
        float4 cl = MrdGSampleRel(src, pitch, w, h, cx, cy, off, 0.0f, edge, is16f);
        float Y = MrdGLuma(cl);
        float cb = 0.0f;
        float cr = 0.0f;
        int nt = i0 < 1 ? 1 : i0;
        for (int k = 0; k < nt; ++k)
        {
            float dxk = off + p[7] - p[8] * (float)k / (float)nt;
            float4 cc = MrdGSampleRel(src, pitch, w, h, cx, cy, dxk, 0.0f, edge, is16f);
            float yk = MrdGLuma(cc);
            cb += (cc.x - yk) / 1.8556f;
            cr += (cc.z - yk) / 1.5748f;
        }
        cb = cb / (float)nt * p[11];
        cr = cr / (float)nt * p[11];
        float snow = (MrdHash01((unsigned int)(int)floor(layerX0 + (float)x), row, salt ^ 0x2C1B3C6Du) - 0.5f) *
                     (p[10] + band * p[4] * 0.5f);
        float Yn = Y + snow;
        float R = Yn + 1.5748f * cr;
        float B = Yn + 1.8556f * cb;
        float G = (Yn - 0.2126f * R - 0.0722f * B) / 0.7152f;
        o.z = R;
        o.y = G;
        o.x = B;
        o.w = cl.w;
        return o;
    }
    if (op == 12)
    {
        float ly = layerY0 + (float)y + 0.5f;
        float v = ly / p[1];
        float ry = ly + p[0];
        ry = ry - p[1] * floor(ry / p[1]);
        float dy = ry - ly;
        float wob = p[2] * sin(6.2831853f * (v * p[3] + p[4]));
        float4 cm = MrdGSampleRel(src, pitch, w, h, cx, cy, wob, dy, edge, is16f);
        float4 crs = MrdGSampleRel(src, pitch, w, h, cx, cy, wob - p[5], dy, edge, is16f);
        float4 cbs = MrdGSampleRel(src, pitch, w, h, cx, cy, wob + p[5], dy, edge, is16f);
        float r = crs.z;
        float g = cm.y;
        float b = cbs.x;
        float Y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        r = Y + (r - Y) * p[11];
        g = Y + (g - Y) * p[11];
        b = Y + (b - Y) * p[11];
        if (p[12] != 0.0f)
        {
            r = r * (1.0f - p[12]);
            g = g * (1.0f - p[12]);
            b = b * (1.0f - p[12]);
        }
        float bs = 0.5f + 0.5f * sin(6.2831853f * (v * p[7] + p[8]));
        float b2 = bs * bs;
        float b4 = b2 * b2;
        float bar = b4 * b4 * p[6];
        unsigned int row = (unsigned int)(int)floor(ly);
        float n = (MrdHash01((unsigned int)(int)floor(layerX0 + (float)x), row, salt) - 0.5f) * p[9];
        float sl = (row & 1u) ? 1.0f - p[10] : 1.0f;
        r = (r + bar + n) * sl;
        g = (g + bar + n) * sl;
        b = (b + bar + n) * sl;
        float al = cm.w;
        al = al > crs.w ? al : crs.w;
        al = al > cbs.w ? al : cbs.w;
        o.z = r;
        o.y = g;
        o.x = b;
        o.w = al;
        return o;
    }
    if (op == 13)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float B = p[4];
        float bxf = floor(lx / B);
        float byf = floor(ly / B);
        unsigned int bx = (unsigned int)(int)bxf;
        unsigned int by = (unsigned int)(int)byf;
        unsigned int seg = (unsigned int)(int)floor(ly / (B * 0.5f));
        float tear = 0.0f;
        if (MrdHash01(seg, 3u, salt) < p[3]) tear = (2.0f * MrdHash01(seg, 4u, salt) - 1.0f) * p[9];
        if (MrdHash01(bx, by, salt) >= p[0])
        {
            return MrdGSampleRel(src, pitch, w, h, cx, cy, floor(tear), 0.0f, edge, is16f);
        }
        float wsum = p[5] + p[6] + p[7] + p[8];
        float pick = MrdHash01(bx, by, salt ^ 0x2C1B3C6Du) * (wsum > 0.0f ? wsum : 1.0f);
        float ccx = (bxf + 0.5f) * B - lx;
        float ccy = (byf + 0.5f) * B - ly;
        if (pick < p[5])
        {
            float sx = floor((2.0f * MrdHash01(bx, by, salt ^ 0x297A2D39u) - 1.0f) * p[1] + 0.5f) * B;
            float sy = floor((2.0f * MrdHash01(bx, by, salt ^ 0x5851F42Du) - 1.0f) * p[1] + 0.5f) * B;
            return MrdGSampleRel(src, pitch, w, h, cx, cy, sx + floor(tear), sy, edge, is16f);
        }
        if (pick < p[5] + p[6])
        {
            return MrdGSampleRel(src, pitch, w, h, cx, cy, floor(ccx), floor(ccy), edge, is16f);
        }
        if (pick < p[5] + p[6] + p[7])
        {
            float4 c = MrdGSampleRel(src, pitch, w, h, cx, cy, floor(ccx), floor(ccy), edge, is16f);
            float lv = p[2] > 1.0f ? p[2] - 1.0f : 1.0f;
            float hr = MrdHash01(bx, by, salt ^ 0x68E31DA4u);
            c.z = floor((c.z * 0.6f + hr * 0.6f) * lv + 0.5f) / lv;
            c.y = floor(c.y * lv + 0.5f) / lv;
            c.x = floor((c.x * 0.6f + (1.0f - hr) * 0.6f) * lv + 0.5f) / lv;
            return c;
        }
        unsigned int sx4 = (unsigned int)(int)floor(lx / (B * 0.25f));
        unsigned int sy4 = (unsigned int)(int)floor(ly / (B * 0.25f));
        float4 c0 = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        o.z = MrdHash01(sx4, sy4, salt ^ 1u);
        o.y = MrdHash01(sx4, sy4, salt ^ 2u);
        o.x = MrdHash01(sx4, sy4, salt ^ 3u);
        o.w = c0.w;
        return o;
    }
    if (op == 14)
    {
        float kC[64] = {
            0.353553391f, 0.353553391f, 0.353553391f, 0.353553391f, 0.353553391f, 0.353553391f,
            0.353553391f, 0.353553391f, 0.490392640f, 0.415734806f, 0.277785117f, 0.097545161f,
            -0.097545161f, -0.277785117f, -0.415734806f, -0.490392640f, 0.461939766f, 0.191341716f,
            -0.191341716f, -0.461939766f, -0.461939766f, -0.191341716f, 0.191341716f, 0.461939766f,
            0.415734806f, -0.097545161f, -0.490392640f, -0.277785117f, 0.277785117f, 0.490392640f,
            0.097545161f, -0.415734806f, 0.353553391f, -0.353553391f, -0.353553391f, 0.353553391f,
            0.353553391f, -0.353553391f, -0.353553391f, 0.353553391f, 0.277785117f, -0.490392640f,
            0.097545161f, 0.415734806f, -0.415734806f, -0.097545161f, 0.490392640f, -0.277785117f,
            0.191341716f, -0.461939766f, 0.461939766f, -0.191341716f, -0.191341716f, 0.461939766f,
            -0.461939766f, 0.191341716f, 0.097545161f, -0.277785117f, 0.415734806f, -0.490392640f,
            0.490392640f, -0.415734806f, 0.277785117f, -0.097545161f};
        float kQy[64] = {
            16.0f, 11.0f, 10.0f, 16.0f, 24.0f, 40.0f, 51.0f, 61.0f, 12.0f, 12.0f, 14.0f, 19.0f,
            26.0f, 58.0f, 60.0f, 55.0f, 14.0f, 13.0f, 16.0f, 24.0f, 40.0f, 57.0f, 69.0f, 56.0f,
            14.0f, 17.0f, 22.0f, 29.0f, 51.0f, 87.0f, 80.0f, 62.0f, 18.0f, 22.0f, 37.0f, 56.0f,
            68.0f, 109.0f, 103.0f, 77.0f, 24.0f, 35.0f, 55.0f, 64.0f, 81.0f, 104.0f, 113.0f, 92.0f,
            49.0f, 64.0f, 78.0f, 87.0f, 103.0f, 121.0f, 120.0f, 101.0f, 72.0f, 92.0f, 95.0f, 98.0f,
            112.0f, 100.0f, 103.0f, 99.0f};
        float kQc[64] = {
            17.0f, 18.0f, 24.0f, 47.0f, 99.0f, 99.0f, 99.0f, 99.0f, 18.0f, 21.0f, 26.0f, 66.0f,
            99.0f, 99.0f, 99.0f, 99.0f, 24.0f, 26.0f, 56.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f,
            47.0f, 66.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f,
            99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f,
            99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f, 99.0f,
            99.0f, 99.0f, 99.0f, 99.0f};
        float q = p[0];
        float B = 8.0f * q;
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float bxf = floor(lx / B);
        float byf = floor(ly / B);
        int u0 = (int)floor((lx - bxf * B) / q);
        int v0 = (int)floor((ly - byf * B) / q);
        u0 = u0 < 0 ? 0 : (u0 > 7 ? 7 : u0);
        v0 = v0 < 0 ? 0 : (v0 > 7 ? 7 : v0);
        float sy[64];
        float sb[64];
        float sr[64];
        for (int j = 0; j < 8; ++j)
        {
            for (int i = 0; i < 8; ++i)
            {
                float rx = bxf * B + ((float)i + 0.5f) * q - lx;
                float ry = byf * B + ((float)j + 0.5f) * q - ly;
                float4 c = MrdGTap(src, pitch, w, h, cx + (int)floor(rx + 0.5f), cy + (int)floor(ry + 0.5f),
                                   edge, is16f);
                float Y = 0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x;
                sy[j * 8 + i] = Y;
                sb[j * 8 + i] = (c.x - Y) / 1.8556f;
                sr[j * 8 + i] = (c.z - Y) / 1.5748f;
            }
        }
        unsigned int ubx = (unsigned int)(int)bxf;
        unsigned int uby = (unsigned int)(int)byf;
        int err = MrdHash01(ubx, uby, salt) < p[5] ? 1 : 0;
        int ak = 1 + (int)(MrdHash01(ubx, uby, salt ^ 0x68E31DA4u) * 62.99f);
        float rec[3];
        for (int ch = 0; ch < 3; ++ch)
        {
            float T[64];
            float C[64];
            for (int u = 0; u < 8; ++u)
            {
                for (int j = 0; j < 8; ++j)
                {
                    float acc = 0.0f;
                    for (int i = 0; i < 8; ++i)
                    {
                        float sv = ch == 0 ? sy[j * 8 + i] : (ch == 1 ? sb[j * 8 + i] : sr[j * 8 + i]);
                        acc += sv * kC[u * 8 + i];
                    }
                    T[u * 8 + j] = acc;
                }
            }
            for (int v = 0; v < 8; ++v)
            {
                for (int u = 0; u < 8; ++u)
                {
                    float acc = 0.0f;
                    for (int j = 0; j < 8; ++j) acc += T[u * 8 + j] * kC[v * 8 + j];
                    int band = u + v;
                    acc = acc * (band < 2 ? p[2] : (band < 6 ? p[3] : p[4]));
                    float qt = ch == 0 ? kQy[v * 8 + u] : kQc[v * 8 + u];
                    float qs = floor((qt * p[1] + 50.0f) / 100.0f);
                    qs = (qs < 1.0f ? 1.0f : qs) / 255.0f;
                    float cq = floor(acc / qs + 0.5f) * qs;
                    if (err && (v * 8 + u == 0 || v * 8 + u == ak))
                    {
                        cq = cq + (MrdHash01(ubx, uby, salt ^ (unsigned int)(ch * 8 + (v * 8 + u == 0 ? 1 : 2))) - 0.5f) *
                                      2.0f * p[6];
                    }
                    C[v * 8 + u] = cq;
                }
            }
            float val = 0.0f;
            for (int v = 0; v < 8; ++v)
            {
                for (int u = 0; u < 8; ++u) val += C[v * 8 + u] * kC[u * 8 + u0] * kC[v * 8 + v0];
            }
            rec[ch] = val;
        }
        float R = rec[0] + 1.5748f * rec[2];
        float Bl = rec[0] + 1.8556f * rec[1];
        float G = (rec[0] - 0.2126f * R - 0.0722f * Bl) / 0.7152f;
        o.z = R;
        o.y = G;
        o.x = Bl;
        o.w = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f).w;
        return o;
    }
    if (op == 15)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float kTau = 6.28318530717958647692f;
        float dx = lx - p[0];
        float dy = ly - p[1];
        float r2 = dx * dx + dy * dy;
        float r = sqrt(r2);
        float sc = p[5];
        float gs = p[9] * sc;
        float lum = exp(-r2 / (2.0f * gs * gs)) * p[10];
        float cs = 0.15f * gs;
        lum += exp(-r2 / (2.0f * cs * cs)) * p[10] * 2.0f;
        if (p[13] > 0.0f)
        {
            float ca = cos(p[14]);
            float sa = sin(p[14]);
            float sx = dx * ca + dy * sa;
            float sy = -dx * sa + dy * ca;
            float th = p[12] * sc;
            float sl = p[11] * sc;
            lum += exp(-sy * sy / (2.0f * th * th)) * exp(-MrdGAbs(sx) / sl) * p[13];
        }
        if (p[16] > 0.0f && p[15] >= 1.0f)
        {
            float ang = atan2(dy, dx) - p[18];
            float cm = MrdGAbs(cos(p[15] * ang * 0.5f));
            float c2 = cm * cm;
            float c4 = c2 * c2;
            float c8 = c4 * c4;
            lum += c8 * c8 * exp(-r / (p[17] * sc)) * p[16];
        }
        float fr = lum * p[6];
        float fg = lum * p[7];
        float fb = lum * p[8];
        if (p[21] > 0.0f)
        {
            float hw = p[20] * sc;
            for (int ch = 0; ch < 3; ++ch)
            {
                float R = p[19] * sc * (1.0f + (float)(ch - 1) * p[22]);
                float dd = r - R;
                float hh = exp(-dd * dd / (2.0f * hw * hw)) * p[21];
                if (ch == 0) fr += hh;
                if (ch == 1) fg += hh;
                if (ch == 2) fb += hh;
            }
        }
        int ng = i0 < 0 ? 0 : (i0 > 16 ? 16 : i0);
        int np = i1 < 3 ? 0 : (i1 > 12 ? 12 : i1);
        float axx = p[2] - p[0];
        float axy = p[3] - p[1];
        for (int k = 0; k < ng; ++k)
        {
            unsigned int uk = (unsigned int)k;
            float t = 1.0f + (0.2f + 1.8f * MrdHash01(uk, 1u, salt) - 1.0f) * p[25];
            float gx = p[0] + axx * t;
            float gy = p[1] + axy * t;
            float size = p[24] * sc * (0.3f + 1.2f * MrdHash01(uk, 2u, salt));
            float ex = lx - gx;
            float ey = ly - gy;
            float er = sqrt(ex * ex + ey * ey);
            float M = er;
            if (np > 0)
            {
                float md = -1e30f;
                for (int q = 0; q < np; ++q)
                {
                    float th = p[27] + ((float)q + 0.5f) * kTau / (float)np;
                    float d = ex * cos(th) + ey * sin(th);
                    md = d > md ? d : md;
                }
                M = md / cos(3.14159265f / (float)np);
            }
            float cov = 1.0f - MrdGSmooth(size * (1.0f - p[26]), size, M);
            if (cov <= 0.0f) continue;
            float hue = MrdHash01(uk, 3u, salt);
            float br = p[23] * (0.3f + 0.7f * MrdHash01(uk, 4u, salt)) * cov;
            fr += br * (0.6f + 0.4f * cos(kTau * hue)) * p[6];
            fg += br * (0.6f + 0.4f * cos(kTau * (hue + 0.33333333f))) * p[7];
            fb += br * (0.6f + 0.4f * cos(kTau * (hue + 0.66666667f))) * p[8];
        }
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), fr * p[4], fg * p[4],
                             fb * p[4], p[28] > 0.5f ? 1 : 0);
    }
    if (op == 16)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float gr = p[26];
        float gg = p[27];
        float gb = p[28];
        int nl = i0 < 1 ? 1 : (i0 > 2 ? 2 : i0);
        for (int k = 0; k < nl; ++k)
        {
            int b = 13 * k;
            float vx = lx - p[b + 0];
            float vy = ly - p[b + 1];
            float vz = -p[b + 2];
            float dist = sqrt(vx * vx + vy * vy + vz * vz);
            float inv = dist > 1e-6f ? 1.0f / dist : 0.0f;
            float c = (vx * p[b + 3] + vy * p[b + 4] + vz * p[b + 5]) * inv;
            float cone = MrdGSmooth(p[b + 7], p[b + 6], c);
            float lam = p[b + 2] * inv;
            float lam0 = p[b + 2] / p[b + 12];
            float fall = 1.0f;
            if (p[29] > 0.0f) fall = pow(p[b + 12] * inv, p[29]);
            float k0 = p[b + 8] * cone * fall * (lam0 > 1e-6f ? lam / lam0 : 0.0f);
            gr += k0 * p[b + 9];
            gg += k0 * p[b + 10];
            gb += k0 * p[b + 11];
        }
        float4 c0 = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        o.z = c0.z * gr;
        o.y = c0.y * gg;
        o.x = c0.x * gb;
        o.w = c0.w;
        return o;
    }
    if (op == 17)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float fr = 0.0f;
        float fg = 0.0f;
        float fb = 0.0f;
        int ns = i0 < 0 ? 0 : (i0 > 4 ? 4 : i0);
        for (int k = 0; k < ns; ++k)
        {
            int b = 7 * k;
            float dx = lx - p[b + 0];
            float dy = ly - p[b + 1];
            float r2 = dx * dx + dy * dy;
            float sg = p[b + 2] > 1e-3f ? p[b + 2] : 1e-3f;
            float cg = sg * 0.2f;
            float v = (exp(-r2 / (2.0f * sg * sg)) + p[28] * exp(-r2 / (2.0f * cg * cg))) * p[b + 3];
            fr += v * p[b + 4];
            fg += v * p[b + 5];
            fb += v * p[b + 6];
        }
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), fr, fg, fb,
                             p[29] > 0.5f ? 1 : 0);
    }
    if (op == 18)
    {
        float4 c0 = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        if (i1 == 0)
        {
            if (p[19] > 0.5f)
            {
                o.x = 0.0f; o.y = 0.0f; o.z = 0.0f; o.w = 0.0f;
                return o;
            }
            return c0;
        }
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float kTau = 6.28318530717958647692f;
        float dx = lx - p[0];
        float dy = ly - p[1];
        float ca = cos(p[3]);
        float sa = sin(p[3]);
        float fx = dx * ca + dy * sa;
        float fy = -dx * sa + dy * ca;
        float r = sqrt(fx * fx + fy * fy);
        float th = atan2(fy, fx);
        float st = 1.0f + p[4] * (fx > 0.0f ? fx / (r > 1e-6f ? r : 1e-6f) : 0.0f);
        float rn = r / (p[2] * st);
        float v = exp(-rn * rn / (2.0f * p[9] * p[9]));
        int nr = i0 < 0 ? 0 : (i0 > 24 ? 24 : i0);
        for (int k = 0; k < nr; ++k)
        {
            unsigned int uk = (unsigned int)k;
            float ra = kTau * ((float)k + (MrdHash01(uk, 1u, salt) - 0.5f) * p[6]) / (float)nr;
            float da = th - ra;
            da = da - kTau * floor(da / kTau + 0.5f);
            float len = 0.5f + MrdHash01(uk, 2u, salt) * p[6] + (1.0f - p[6]) * 0.5f;
            float aw = exp(-da * da / (2.0f * p[7] * p[7]));
            float along = 1.0f - MrdGSmooth(len * 0.3f, len, rn);
            v += aw * along;
        }
        v = v * p[8];
        float tt = rn > 1.0f ? 1.0f : rn;
        float t1 = tt * 2.0f > 1.0f ? 1.0f : tt * 2.0f;
        float t2 = tt * 2.0f - 1.0f > 0.0f ? tt * 2.0f - 1.0f : 0.0f;
        float mr = p[10] + (p[13] - p[10]) * t1;
        float mg = p[11] + (p[14] - p[11]) * t1;
        float mb = p[12] + (p[15] - p[12]) * t1;
        float crr = mr + (p[16] - mr) * t2;
        float cgg = mg + (p[17] - mg) * t2;
        float cbb = mb + (p[18] - mb) * t2;
        return MrdGLightOver(c0, v * crr, v * cgg, v * cbb, p[19] > 0.5f ? 1 : 0);
    }
    if (op == 19)
    {
        float kTau = 6.28318530717958647692f;
        float qx = (layerX0 + (float)x + 0.5f) * invDsx - p[17];
        float qy = (layerY0 + (float)y + 0.5f) * invDsy - p[18];
        int np = i0 < 3 ? 0 : (i0 > 12 ? 12 : i0);
        float C = p[0];
        float gx = floor(qx / C);
        float gy = floor(qy / C);
        float fr = 0.0f;
        float fg = 0.0f;
        float fb = 0.0f;
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i)
            {
                unsigned int ux = (unsigned int)(int)(gx + (float)i);
                unsigned int uy = (unsigned int)(int)(gy + (float)j);
                if (MrdHash01(ux, uy, salt) >= p[1]) continue;
                float bx = (gx + (float)i + MrdHash01(ux, uy, salt ^ 0x2C1B3C6Du)) * C;
                float by = (gy + (float)j + MrdHash01(ux, uy, salt ^ 0x297A2D39u)) * C;
                float R = p[2] * (1.0f + (2.0f * MrdHash01(ux, uy, salt ^ 0x5851F42Du) - 1.0f) * p[3]);
                R = R < 0.5f ? 0.5f : (R > C ? C : R);
                float ex = qx - bx;
                float ey = qy - by;
                float M = sqrt(ex * ex + ey * ey);
                if (np > 0)
                {
                    float md = -1e30f;
                    for (int k = 0; k < np; ++k)
                    {
                        float th = p[4] + ((float)k + 0.5f) * kTau / (float)np;
                        float d = ex * cos(th) + ey * sin(th);
                        md = d > md ? d : md;
                    }
                    M = md / cos(3.14159265f / (float)np);
                }
                float aa = R * p[5] > invDsx ? R * p[5] : invDsx;
                float cov = 1.0f - MrdGSmooth(R - aa, R, M);
                if (cov <= 0.0f) continue;
                cov = cov * (1.0f + p[6] * MrdGSmooth(R * 0.5f, R, M));
                float m = MrdHash01(ux, uy, salt ^ 0x68E31DA4u);
                float hj = (MrdHash01(ux, uy, salt ^ 0x27220A95u) - 0.5f) * p[13];
                float tw = 1.0f - p[15] +
                           p[15] * (0.5f + 0.5f * sin(kTau * (p[16] + MrdHash01(ux, uy, salt ^ 0x1B873593u))));
                float br = p[14] * (0.4f + 0.6f * MrdHash01(ux, uy, salt ^ 0x7FEB352Du)) * tw * cov;
                fr += br * (p[7] + (p[10] - p[7]) * m) * (1.0f + hj);
                fg += br * (p[8] + (p[11] - p[8]) * m);
                fb += br * (p[9] + (p[12] - p[9]) * m) * (1.0f - hj);
            }
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), fr, fg, fb,
                             p[19] > 0.5f ? 1 : 0);
    }
    if (op == 20)
    {
        float kTau = 6.28318530717958647692f;
        float fx = (layerX0 + (float)x + 0.5f) * invDsx - p[14];
        float fy = (layerY0 + (float)y + 0.5f) * invDsy - p[15];
        float aa = 0.5f * invDsx;
        float fr = 0.0f;
        float fg = 0.0f;
        float fb = 0.0f;
        for (int L = 0; L < 2; ++L)
        {
            float C = L == 0 ? p[0] : p[1];
            unsigned int sl = salt ^ (L == 0 ? 0u : 0x5851F42Du);
            float gx = floor(fx / C);
            float gy = floor(fy / C);
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i)
                {
                    unsigned int ux = (unsigned int)(int)(gx + (float)i);
                    unsigned int uy = (unsigned int)(int)(gy + (float)j);
                    if (MrdHash01(ux, uy, sl) >= p[2]) continue;
                    float sx = (gx + (float)i + MrdHash01(ux, uy, sl ^ 0x2C1B3C6Du)) * C;
                    float sy = (gy + (float)j + MrdHash01(ux, uy, sl ^ 0x297A2D39u)) * C;
                    float s0 = p[3] * (0.5f + MrdHash01(ux, uy, sl ^ 0x68E31DA4u));
                    float sg = s0 > aa ? s0 : aa;
                    float ex = fx - sx;
                    float ey = fy - sy;
                    float g = exp(-(ex * ex + ey * ey) / (2.0f * sg * sg)) * (s0 * s0) / (sg * sg);
                    float b = pow(MrdHash01(ux, uy, sl ^ 0x27220A95u), p[4]);
                    float tw = 1.0f - p[7] +
                               p[7] * (0.5f + 0.5f * sin(kTau * (p[8] + MrdHash01(ux, uy, sl ^ 0x1B873593u))));
                    float t = (MrdHash01(ux, uy, sl ^ 0x7FEB352Du) - 0.5f) * p[6];
                    float v = g * b * tw * p[5];
                    fr += v * (1.0f + t);
                    fg += v;
                    fb += v * (1.0f - t);
                }
        }
        if (p[9] > 0.0f)
        {
            float n = MrdValueNoise01(fx, fy, p[10], (unsigned int)i1) * 0.65f +
                      MrdValueNoise01(fx, fy, p[10] * 0.4f, (unsigned int)i1 ^ 0x68E31DA4u) * 0.35f;
            float m = (n - 0.45f > 0.0f ? n - 0.45f : 0.0f) * 2.0f * p[9];
            fr += m * p[11];
            fg += m * p[12];
            fb += m * p[13];
        }
        if (i0 == 2)
        {
            o.z = fr;
            o.y = fg;
            o.x = fb;
            o.w = 1.0f;
            return o;
        }
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), fr, fg, fb, 0);
    }
    if (op == 21)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float org = 1.0f;
        if (p[24] > 0.0f)
        {
            float nx = lx * invDsx - p[26];
            float ny = ly * invDsy - p[27];
            float n = MrdValueNoise01(nx, ny, p[25], salt ^ 0x68E31DA4u) * 0.65f +
                      MrdValueNoise01(nx, ny, p[25] * 0.45f, salt ^ 0x2C1B3C6Du) * 0.35f;
            org = 1.0f - p[24] + p[24] * 2.0f * n;
        }
        float fr = 0.0f;
        float fg = 0.0f;
        float fb = 0.0f;
        int nb = i0 < 0 ? 0 : (i0 > 4 ? 4 : i0);
        for (int k = 0; k < nb; ++k)
        {
            float dx = (lx - p[4 * k]) / p[4 * k + 2];
            float dy = (ly - p[4 * k + 1]) / p[4 * k + 3];
            float g = exp(-0.5f * (dx * dx + dy * dy));
            float m = MrdHash01((unsigned int)k, 9u, salt);
            fr += g * (p[16] + (p[19] - p[16]) * m);
            fg += g * (p[17] + (p[20] - p[17]) * m);
            fb += g * (p[18] + (p[21] - p[18]) * m);
        }
        fr = fr * p[22] * org;
        fg = fg * p[22] * org;
        fb = fb * p[22] * org;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        if (p[23] > 0.5f)
        {
            float qr = fr > 1.0f ? 1.0f : fr;
            float qg = fg > 1.0f ? 1.0f : fg;
            float qb = fb > 1.0f ? 1.0f : fb;
            float ga = qr > qg ? qr : qg;
            ga = ga > qb ? ga : qb;
            float sr = S.z * S.w;
            float sgg = S.y * S.w;
            float sb = S.x * S.w;
            float oa = S.w + ga * (1.0f - S.w);
            float inv = 1.0f / (oa > 1e-6f ? oa : 1e-6f);
            o.z = (sr + qr - sr * qr) * inv;
            o.y = (sgg + qg - sgg * qg) * inv;
            o.x = (sb + qb - sb * qb) * inv;
            o.w = oa;
            return o;
        }
        return MrdGLightOver(S, fr, fg, fb, 0);
    }
    if (op == 22)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float fr = 0.0f;
        float fg = 0.0f;
        float fb = 0.0f;
        int nf = i0 < 0 ? 0 : (i0 > 6 ? 6 : i0);
        for (int k = 0; k < nf; ++k)
        {
            float dx = lx - p[4 * k];
            float dy = ly - p[4 * k + 1];
            float r2 = dx * dx + dy * dy;
            float sg = p[4 * k + 2] > 1e-3f ? p[4 * k + 2] : 1e-3f;
            float cg = sg * 0.15f;
            float v = (exp(-r2 / (2.0f * sg * sg)) + p[28] * exp(-r2 / (2.0f * cg * cg))) * p[4 * k + 3];
            fr += v * p[25];
            fg += v * p[26];
            fb += v * p[27];
        }
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        S.z = S.z * (1.0f + p[24]);
        S.y = S.y * (1.0f + p[24]);
        S.x = S.x * (1.0f + p[24]);
        return MrdGLightOver(S, fr, fg, fb, p[29] > 0.5f ? 1 : 0);
    }
    if (op == 23)
    {
        float kTau = 6.28318530717958647692f;
        float fx = (layerX0 + (float)x + 0.5f) * invDsx - p[10];
        float fy = (layerY0 + (float)y + 0.5f) * invDsy - p[11];
        int nw = i0 < 3 ? 3 : (i0 > 16 ? 16 : i0);
        float nrm = 1.0f / sqrt((float)nw);
        float sv[16];
        float vx[16];
        float vy[16];
        float tr = 0.0f;
        float dh = 0.0f;
        for (int k = 0; k < nw; ++k)
        {
            unsigned int uk = (unsigned int)k;
            float th = p[13] + (MrdHash01(uk, 1u, salt) - 0.5f) * kTau * p[14];
            float lam = p[0] * (1.0f + (MrdHash01(uk, 2u, salt) - 0.5f) * p[12]);
            vx[k] = cos(th);
            vy[k] = sin(th);
            float t = MrdHash01(uk, 3u, salt) + p[1] * (0.5f + MrdHash01(uk, 4u, salt));
            float ph = kTau * ((fx * vx[k] + fy * vy[k]) / lam + (t - floor(t)));
            sv[k] = sin(ph) * nrm;
            tr -= sv[k];
            for (int j = 0; j < k; ++j)
            {
                float cr = vx[j] * vy[k] - vy[j] * vx[k];
                dh += sv[j] * sv[k] * cr * cr;
            }
        }
        float det = 1.0f + p[2] * tr + p[2] * p[2] * dh;
        float ad = MrdGAbs(det) > 1e-3f ? MrdGAbs(det) : 1e-3f;
        float v = pow(1.0f / ad, p[3]);
        v = v < p[4] ? v : p[4];
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        if (i1 == 2)
        {
            o.z = S.z * (p[9] + v * p[5] * p[6]);
            o.y = S.y * (p[9] + v * p[5] * p[7]);
            o.x = S.x * (p[9] + v * p[5] * p[8]);
            o.w = S.w;
            return o;
        }
        float li = (v - 1.0f > 0.0f ? v - 1.0f : 0.0f) * p[5];
        return MrdGLightOver(S, li * p[6], li * p[7], li * p[8], 0);
    }
    if (op == 24)
    {
        int K = i0 < 1 ? 1 : (i0 > 12 ? 12 : i0);
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float sx0 = layerX0 - (float)offX;
        float sy0 = layerY0 - (float)offY;
        float pr = 0.0f;
        float pg = 0.0f;
        float pb = 0.0f;
        float pa = 0.0f;
        for (int j = 0; j <= 2 * K; ++j)
        {
            int k = i1 ? j - K : K - j;
            float kk = (float)k - p[3];
            float f = exp(p[2] * kk);
            float th = p[4] * kk;
            float cs = cos(th);
            float sn = sin(th);
            float ux = lx - p[0];
            float uy = ly - p[1];
            float qx = p[0] + (cs * ux + sn * uy) / f;
            float qy = p[1] + (cs * uy - sn * ux) / f;
            float4 c = MrdWarpSample(src, pitch, w, h, qx - sx0, qy - sy0, edge, is16f);
            float wgt = (1.0f - pa) * c.w;
            pr += wgt * c.z;
            pg += wgt * c.y;
            pb += wgt * c.x;
            pa += wgt;
        }
        float inv = pa > 1e-9f ? 1.0f / pa : 0.0f;
        o.z = pr * inv;
        o.y = pg * inv;
        o.x = pb * inv;
        o.w = pa;
        return o;
    }
    if (op == 25)
    {
        int n = i0 < 1 ? 1 : i0;
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float sx0 = layerX0 - (float)offX;
        float sy0 = layerY0 - (float)offY;
        float pr = 0.0f;
        float pg = 0.0f;
        float pb = 0.0f;
        for (int s = 0; s < n; ++s)
        {
            float t = n > 1 ? (float)s / (float)(n - 1) : 0.5f;
            float sc = p[2] + (p[3] - p[2]) * t;
            float rot = p[4] + (p[5] - p[4]) * t;
            float shx = p[6] + (p[8] - p[6]) * t;
            float shy = p[7] + (p[9] - p[7]) * t;
            float cs = cos(rot);
            float sn = sin(rot);
            float ux = lx - p[0] - shx;
            float uy = ly - p[1] - shy;
            float qx = p[0] + (cs * ux + sn * uy) / sc;
            float qy = p[1] + (cs * uy - sn * ux) / sc;
            float4 c = MrdWarpSample(src, pitch, w, h, qx - sx0, qy - sy0, edge, is16f);
            float l = MrdGLuma(c);
            float k = MrdGKnee(l, p[10], p[11]) / (l > 1e-6f ? l : 1e-6f) * c.w;
            pr += c.z * k;
            pg += c.y * k;
            pb += c.x * k;
        }
        float wgt = p[12] / (float)n;
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), pr * wgt * p[13], pg * wgt * p[14],
                             pb * wgt * p[15], p[16] > 0.5f ? 1 : 0);
    }
    if (op == 26)
    {
        return MrdSparklePixel(src, pitch, w, h, src, pitch, w, h, 0, 0, 0, 0, is16f, x, y, cx, cy, layerX0,
                               layerY0, invDsx, invDsy, edge, i0, salt, p[0], p[1], p[2], p[3], p[4], p[5],
                               p[6], p[7], p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]);
    }
    if (op == 27)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        float4 d = MrdGDust(fx, fy, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9], salt);
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        bool light = i0 == 2 || (i0 == 3 && d.z > 0.5f);
        float cr = light ? p[14] : p[11];
        float cg = light ? p[15] : p[12];
        float cb = light ? p[16] : p[13];
        float kTau = 6.28318530717958647692f;
        cr = cr * (1.0f - p[17] + p[17] * (0.5f + 0.5f * cos(kTau * d.y)));
        cg = cg * (1.0f - p[17] + p[17] * (0.5f + 0.5f * cos(kTau * (d.y - 0.33333333f))));
        cb = cb * (1.0f - p[17] + p[17] * (0.5f + 0.5f * cos(kTau * (d.y - 0.66666667f))));
        float k = d.x * p[10];
        o.z = S.z + (cr - S.z) * k;
        o.y = S.y + (cg - S.y) * k;
        o.x = S.x + (cb - S.x) * k;
        o.w = S.w;
        return o;
    }
    if (op == 28)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        float per = p[1] + p[8];
        float yy = fy + p[7];
        yy = yy - per * floor(yy / per);
        float4 S;
        if (i1 && yy >= p[1])
        {
            S.x = 0.0f; S.y = 0.0f; S.z = 0.0f; S.w = 1.0f;
        }
        else
        {
            S = MrdGSampleRel(src, pitch, w, h, cx, cy, -p[9] / invDsx, (yy - fy - p[10]) / invDsy, edge, is16f);
        }
        if (fx < p[2] || fx > p[0] - p[2])
        {
            float hx = fx < p[2] ? 0.5f * p[2] : p[0] - 0.5f * p[2];
            float hc = MrdGSprocket(fx, fy, hx, p[3], p[4], p[5], p[6], p[7], p[17]);
            if (i0 == 1)
            {
                o.z = p[11]; o.y = p[12]; o.x = p[13]; o.w = 1.0f - hc;
                return o;
            }
            o.z = p[11] + (p[14] - p[11]) * hc;
            o.y = p[12] + (p[15] - p[12]) * hc;
            o.x = p[13] + (p[16] - p[13]) * hc;
            o.w = 1.0f;
            return o;
        }
        return S;
    }
    if (op == 29)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        int oc = i0 < 1 ? 1 : (i0 > 6 ? 6 : i0);
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        if (p[1] > 0.0f)
        {
            float n = MrdFbm01(fx, fy, p[0], salt, oc);
            float m = MrdGSmooth(p[2], p[2] + p[3], n) * p[1];
            S.z = S.z * (1.0f - m + m * p[4]);
            S.y = S.y * (1.0f - m + m * p[5]);
            S.x = S.x * (1.0f - m + m * p[6]);
        }
        if (p[8] > 0.0f)
        {
            float g = 1.0f - p[8] * MrdFbm01(fx, fy, p[7], salt ^ 0x68E31DA4u, oc);
            S.z = S.z * g;
            S.y = S.y * g;
            S.x = S.x * g;
        }
        if (p[12] > 0.0f)
        {
            float4 d = MrdGDust(fx, fy, p[9], p[10], p[11], 0.3f, p[11] * 6.0f, 0.0f, 0.0f, 0.0f, 0.0f, p[17],
                                salt ^ 0x2C1B3C6Du);
            float k = 1.0f - d.x * p[12];
            S.z = S.z * k;
            S.y = S.y * k;
            S.x = S.x * k;
        }
        if (p[16] > 0.0f)
        {
            float col = floor(fx / p[13]);
            unsigned int uc = (unsigned int)(int)col;
            if (MrdHash01(uc, 17u, salt) < p[14])
            {
                float sx = (col + MrdHash01(uc, 18u, salt)) * p[13];
                float y0 = MrdHash01(uc, 19u, salt) * 2000.0f - 500.0f;
                float y1 = y0 + 200.0f + MrdHash01(uc, 20u, salt) * 3000.0f;
                float inside = MrdGSmooth(y0 - 20.0f, y0, fy) * (1.0f - MrdGSmooth(y1, y1 + 20.0f, fy));
                float c = (1.0f - MrdGSmooth(p[15] * 0.5f, p[15] + p[17], MrdGAbs(fx - sx))) * inside * p[16];
                S.z = S.z + (1.0f - S.z) * c;
                S.y = S.y + (1.0f - S.y) * c;
                S.x = S.x + (1.0f - S.x) * c;
            }
        }
        return S;
    }
    if (op == 30)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float de = 1e30f;
        if (i0 != 2) de = fx;
        if (i0 != 1) de = (p[0] - fx) < de ? (p[0] - fx) : de;
        float t = 1.0f - MrdGSmooth(0.0f, p[2], de);
        if (t > 0.0f && p[3] > 0.0f)
        {
            float n = MrdFbm01(fx, fy - p[11] * 40.0f, p[10], salt ^ 0x68E31DA4u, 3);
            float k = t * (0.4f + 1.2f * n) * p[3];
            float u = t * t;
            float lr = (p[7] + (p[4] - p[7]) * u) * k;
            float lg = (p[8] + (p[5] - p[8]) * u) * k;
            float lb = (p[9] + (p[6] - p[9]) * u) * k;
            S.z = S.z + lr - S.z * (lr < 1.0f ? lr : 1.0f);
            S.y = S.y + lg - S.y * (lg < 1.0f ? lg : 1.0f);
            S.x = S.x + lb - S.x * (lb < 1.0f ? lb : 1.0f);
        }
        if (p[12] > 0.0f)
        {
            float hc = 0.0f;
            if (i0 != 2 && fx < p[12]) hc = MrdGSprocket(fx, fy, 0.5f * p[12], p[13], p[14], p[15], 0.3f * p[13], p[16], p[17]);
            if (i0 != 1 && fx > p[0] - p[12])
                hc = MrdGSprocket(fx, fy, p[0] - 0.5f * p[12], p[13], p[14], p[15], 0.3f * p[13], p[16], p[17]);
            bool margin = (i0 != 2 && fx < p[12]) || (i0 != 1 && fx > p[0] - p[12]);
            if (margin)
            {
                S.z = hc * (1.0f + p[3]);
                S.y = hc * (0.8f + p[3] * 0.6f);
                S.x = hc * (0.6f + p[3] * 0.2f);
                S.w = 1.0f;
            }
        }
        if (p[20] > 0.0f)
        {
            float4 d = MrdGDust(fx, fy, 60.0f, p[18], p[19], 0.35f, p[19] * 8.0f, 0.0f, 0.0f, 0.0f, 0.0f, p[17], salt);
            float k = d.x * p[20];
            float c = d.z > 0.5f ? 1.0f : 0.0f;
            S.z = S.z + (c - S.z) * k;
            S.y = S.y + (c - S.y) * k;
            S.x = S.x + (c - S.x) * k;
        }
        if (p[21] > 0.0f)
        {
            float g = (MrdHash01((unsigned int)(int)floor(fx), (unsigned int)(int)floor(fy), salt ^ 0x1B873593u) - 0.5f) * p[21];
            S.z = S.z + g;
            S.y = S.y + g;
            S.x = S.x + g;
        }
        return S;
    }
    if (op == 31)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float vx = p[2] - p[0];
        float vy = p[3] - p[1];
        float len2 = vx * vx + vy * vy > 1e-6f ? vx * vx + vy * vy : 1e-6f;
        float t1 = p[4];
        float t0 = p[4] - p[5];
        float t = ((lx - p[0]) * vx + (ly - p[1]) * vy) / len2;
        t = t < t0 ? t0 : (t > t1 ? t1 : t);
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        float ex = lx - (p[0] + vx * t);
        float ey = ly - (p[1] + vy * t);
        float d2 = ex * ex + ey * ey;
        float sc = 1.0f + (p[12] - 1.0f) * t;
        float wc = p[6] * sc;
        float wg = p[7] * sc;
        float on = 1.0f;
        if (p[4] <= 0.0f || t0 >= 1.0f) on = 0.0f;
        float g = exp(-d2 / (2.0f * wg * wg + 1e-6f)) * p[8] * on;
        float c = exp(-d2 / (2.0f * wc * wc + 1e-6f)) * p[13] * on;
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), g * p[9] + c, g * p[10] + c,
                             g * p[11] + c, p[14] > 0.5f ? 1 : 0);
    }
    if (op == 32)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float X0 = p[0];
        float X1 = p[2];
        float X2 = p[4];
        float X3 = p[6];
        float Y0 = p[1];
        float Y1 = p[3];
        float Y2 = p[5];
        float Y3 = p[7];
        float ya;
        float yb;
        float yc;
        float yd;
        float u;
        if (lx < X1)
        {
            u = (lx - X0) / (X1 - X0 > 1e-3f ? X1 - X0 : 1e-3f);
            ya = Y0 - (Y1 - Y0); yb = Y0; yc = Y1; yd = Y2;
        }
        else if (lx < X2)
        {
            u = (lx - X1) / (X2 - X1 > 1e-3f ? X2 - X1 : 1e-3f);
            ya = Y0; yb = Y1; yc = Y2; yd = Y3;
        }
        else
        {
            u = (lx - X2) / (X3 - X2 > 1e-3f ? X3 - X2 : 1e-3f);
            ya = Y1; yb = Y2; yc = Y3; yd = Y3 + (Y3 - Y2);
        }
        u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
        float u2 = u * u;
        float u3 = u2 * u;
        float yCurve = 0.5f * (2.0f * yb + (yc - ya) * u + (2.0f * ya - 5.0f * yb + 4.0f * yc - yd) * u2 +
                               (3.0f * yb - ya - 3.0f * yc + yd) * u3);
        yCurve += p[8] * sin(6.28318530717958647692f * lx / p[9] + p[10]);
        float hh = yCurve - ly;
        if (hh < -3.0f * p[11] * 0.05f - 2.0f) return MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float bottom = MrdGSmooth(-0.05f * p[11] - 1.0f, 0.0f, hh);
        float fade = exp(-(hh > 0.0f ? hh : 0.0f) / (p[11] > 1e-3f ? p[11] : 1e-3f));
        float n1 = MrdValueNoise01(lx, p[13] * 37.0f, p[12], salt);
        float n2 = MrdValueNoise01(lx * 3.1f, p[13] * 53.0f + 11.0f, p[12], salt ^ 0x68E31DA4u);
        float rays = 0.35f + 0.65f * (0.6f * n1 + 0.4f * n2);
        float k = bottom * fade * rays * p[20];
        float tt = 1.0f - fade;
        float cr = p[14] + (p[17] - p[14]) * tt;
        float cg = p[15] + (p[18] - p[15]) * tt;
        float cb = p[16] + (p[19] - p[16]) * tt;
        return MrdGLightOver(MrdGTap(src, pitch, w, h, cx, cy, edge, is16f), k * cr, k * cg, k * cb, 0);
    }
    if (op == 34)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        int n = i0 < 2 ? 2 : (i0 > 9 ? 9 : i0);
        int nb = i1 < 1 ? 1 : (i1 > 8 ? 8 : i1);
        int oct = i2 < 1 ? 1 : (i2 > 6 ? 6 : i2);
        int nbr = i3 < 0 ? 0 : (i3 > 3 ? 3 : i3);
        float total = 0.0f;
        for (int j = 0; j + 1 < n; ++j)
        {
            float sx = p[2 * j + 2] - p[2 * j];
            float sy = p[2 * j + 3] - p[2 * j + 1];
            total += sqrt(sx * sx + sy * sy);
        }
        total = total > 1e-3f ? total : 1e-3f;
        float wc = p[21] > 1e-3f ? p[21] : 1e-3f;
        float wg = p[22] > 1e-3f ? p[22] : 1e-3f;
        float reach = p[18] * 1.1f + 8.0f * wg + 4.0f * wc + 2.0f;
        float ex = p[2 * n - 2] - p[0];
        float ey = p[2 * n - 1] - p[1];
        float el2 = ex * ex + ey * ey > 1e-6f ? ex * ex + ey * ey : 1e-6f;
        float gp = ((lx - p[0]) * ex + (ly - p[1]) * ey) / el2;
        gp = gp < 0.0f ? 0.0f : (gp > 1.0f ? 1.0f : gp);
        float gs = 0.0f;
        float cs = 0.0f;
        for (int b = 0; b < nb; ++b)
        {
            unsigned int ub = (unsigned int)b;
            unsigned int sb = salt + ub * 0x9E3779B9u;
            float jx = (MrdHash01(ub, 1u, salt) - 0.5f) * 2.0f * p[28];
            float jy = (MrdHash01(ub, 2u, salt) - 0.5f) * 2.0f * p[28];
            float k0 = MrdHash01(ub, 3u, salt) * 97.0f;
            float br = 0.7f + 0.3f * MrdHash01(ub, 4u, salt);
            float qx = lx - gp * jx;
            float qy = ly - gp * jy;
            float dmin = 1e30f;
            float gmin = 0.0f;
            float g0 = 0.0f;
            for (int j = 0; j + 1 < n; ++j)
            {
                float sx = p[2 * j + 2] - p[2 * j];
                float sy = p[2 * j + 3] - p[2 * j + 1];
                float L = sqrt(sx * sx + sy * sy);
                if (L > 1e-3f)
                {
                    float2 z = MrdGZapSeg(qx, qy, p[2 * j], p[2 * j + 1], sx / L, sy / L, L, g0, total, p[18],
                                          p[19], k0, p[20], sb, oct, p[31], 0, reach);
                    if (z.x < dmin)
                    {
                        dmin = z.x;
                        gmin = z.y;
                    }
                }
                g0 += L;
            }
            if (dmin < 1e29f)
            {
                float vis = MrdGSmooth(p[29] - 0.02f, p[29], gmin) * (1.0f - MrdGSmooth(p[30], p[30] + 0.02f, gmin));
                gs += exp(-dmin / wg) * vis * br;
                cs += exp(-dmin * dmin / (2.0f * wc * wc)) * vis * br;
            }
            for (int r = 0; r < nbr; ++r)
            {
                unsigned int ur = ub * 4u + (unsigned int)r;
                float ts = 0.15f + 0.6f * MrdHash01(ur, 5u, salt);
                float vb = MrdGSmooth(p[29] - 0.02f, p[29], ts) * (1.0f - MrdGSmooth(p[30], p[30] + 0.02f, ts));
                if (vb <= 0.0f) continue;
                float at = ts * total;
                float ox = p[2 * n - 2];
                float oy = p[2 * n - 1];
                float tx = 1.0f;
                float ty = 0.0f;
                float acc = 0.0f;
                bool found = false;
                for (int j = 0; j + 1 < n; ++j)
                {
                    float sx = p[2 * j + 2] - p[2 * j];
                    float sy = p[2 * j + 3] - p[2 * j + 1];
                    float L = sqrt(sx * sx + sy * sy);
                    if (!found && L > 1e-3f && at <= acc + L)
                    {
                        float f = (at - acc) / L;
                        ox = p[2 * j] + sx * f;
                        oy = p[2 * j + 1] + sy * f;
                        tx = sx / L;
                        ty = sy / L;
                        found = true;
                    }
                    acc += L;
                }
                float env = 4.0f * ts * (1.0f - ts);
                env = sqrt(env < 0.0f ? 0.0f : (env > 1.0f ? 1.0f : env));
                float D = p[18] * env * MrdGZFbm(k0 + at / p[19], p[20], sb, oct, p[31]);
                ox = ox - ty * D + ts * jx;
                oy = oy + tx * D + ts * jy;
                float ang = (0.35f + 0.5f * MrdHash01(ur, 6u, salt)) * (MrdHash01(ur, 7u, salt) < 0.5f ? -1.0f : 1.0f);
                float ca = cos(ang);
                float sa = sin(ang);
                float bx = tx * ca - ty * sa;
                float by = tx * sa + ty * ca;
                float bl = (0.08f + 0.2f * MrdHash01(ur, 8u, salt)) * total;
                float2 z = MrdGZapSeg(lx, ly, ox, oy, bx, by, bl, 0.0f, bl, 0.5f * p[18], p[19],
                                      k0 + 13.7f + 7.1f * (float)r, p[20], sb ^ 0x68E31DA4u, oct, p[31], 1, reach);
                if (z.x < 1e29f)
                {
                    float fade = (1.0f - z.y) * 0.8f * vb * br;
                    float wg2 = 0.7f * wg;
                    float wc2 = 0.7f * wc;
                    gs += exp(-z.x / wg2) * fade;
                    cs += exp(-z.x * z.x / (2.0f * wc2 * wc2)) * fade;
                }
            }
        }
        return MrdGLightOver(S, gs * p[24] * p[25] + cs * p[23], gs * p[24] * p[26] + cs * p[23],
                             gs * p[24] * p[27] + cs * p[23], 0);
    }
    if (op == 35)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float r = S.z;
        float g = S.y;
        float b = S.x;
        if (p[3] > 0.0f && (p[4] > 0.0f || p[5] > 0.0f))
        {
            float br = 0.0f;
            float bg = 0.0f;
            float bb = 0.0f;
            float ba = 0.0f;
            float ws = 0.0f;
            float hs = 0.0f;
            for (int k = 0; k < 24; ++k)
            {
                float rad = p[3] * sqrt(((float)k + 0.5f) / 24.0f);
                float th = 2.39996323f * (float)k;
                float4 t = MrdGSampleRel(src, pitch, w, h, cx, cy, rad * cos(th), rad * sin(th), edge, is16f);
                float wv = exp(-2.0f * rad * rad / (p[3] * p[3]));
                br += t.z * t.w * wv;
                bg += t.y * t.w * wv;
                bb += t.x * t.w * wv;
                ba += t.w * wv;
                ws += wv;
                hs += MrdGKnee(MrdGLuma(t), p[6], 0.1f) * t.w * wv;
            }
            if (ba > 1e-6f)
            {
                r = r + (br / ba - r) * p[4];
                g = g + (bg / ba - g) * p[4];
                b = b + (bb / ba - b) * p[4];
            }
            float hk = hs / ws * p[5];
            r += hk * p[7];
            g += hk * p[8];
            b += hk * p[9];
        }
        float c3[3];
        c3[0] = r * p[10] * p[16];
        c3[1] = g * p[10] * p[17];
        c3[2] = b * p[10] * p[18];
        for (int k = 0; k < 3; ++k)
        {
            float v = c3[k];
            if (v > 0.0f) v = p[12] * pow(v / p[12], p[11]);
            if (v > 0.0f) v = v * (1.0f + p[14]) / (1.0f + p[14] * v);
            c3[k] = p[13] + (1.0f - p[13]) * v;
        }
        float l = 0.2126f * c3[0] + 0.7152f * c3[1] + 0.0722f * c3[2];
        for (int k = 0; k < 3; ++k)
        {
            float v = l + (c3[k] - l) * p[15];
            float o = v < 1.0f ? 1.0f - v : 0.0f;
            c3[k] = v + p[19] * p[20 + k] * o;
        }
        if (p[23] > 0.0f)
        {
            float vx = fx / p[0] * 2.0f - 1.0f;
            float vy = fy / p[1] * 2.0f - 1.0f;
            float d = sqrt(0.5f * (vx * vx + vy * vy));
            float v = MrdGSmooth(p[24], p[24] + p[25], d) * p[23];
            for (int k = 0; k < 3; ++k) c3[k] = c3[k] * (1.0f - v);
        }
        if (p[26] > 0.0f)
        {
            float n = 2.0f * MrdValueNoise01(fx, fy, p[27], salt) - 1.0f;
            float lm = l < 0.0f ? 0.0f : (l > 1.0f ? 1.0f : l);
            float k = n * p[26] * (0.35f + 2.6f * lm * (1.0f - lm));
            for (int q = 0; q < 3; ++q) c3[q] = c3[q] + k;
        }
        float4 o;
        o.z = S.z + (c3[0] - S.z) * p[28];
        o.y = S.y + (c3[1] - S.y) * p[28];
        o.x = S.x + (c3[2] - S.x) * p[28];
        o.w = S.w;
        return o;
    }
    if (op == 36)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float l = MrdGLuma(S);
        float lm = l < 0.0f ? 0.0f : (l > 1.0f ? 1.0f : l);
        float resp = p[9] * (1.0f - lm) * (1.0f - lm) + p[10] * 2.0f * lm * (1.0f - lm) + p[11] * lm * lm;
        float shot = 1.0f + p[13] * (sqrt(lm) - 1.0f);
        float k = p[0] * resp * shot;
        float mono = (2.0f * MrdValueNoise01(fx, fy, p[1], salt) - 1.0f) * (1.0f - p[12]) +
                     (2.0f * MrdValueNoise01(fx, fy, 2.0f * p[1], salt ^ 0x5BD1E995u) - 1.0f) * p[12];
        float o3[3];
        o3[0] = S.z;
        o3[1] = S.y;
        o3[2] = S.x;
        for (int q = 0; q < 3; ++q)
        {
            unsigned int sq = salt + (unsigned int)(q + 1) * 0x9E3779B9u;
            float cs = p[1] * p[2 + q];
            float nc = (2.0f * MrdValueNoise01(fx, fy, cs, sq) - 1.0f) * (1.0f - p[12]) +
                       (2.0f * MrdValueNoise01(fx, fy, 2.0f * cs, sq ^ 0x5BD1E995u) - 1.0f) * p[12];
            o3[q] = o3[q] + (mono + (nc - mono) * p[8]) * k * p[5 + q];
        }
        float4 o;
        o.z = o3[0];
        o.y = o3[1];
        o.x = o3[2];
        o.w = S.w;
        return o;
    }
    if (op == 37)
    {
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        int M = i3 < 2 ? 2 : (i3 > 64 ? 64 : i3);
        int vert = i0 == 1 ? 1 : 0;
        int lxi = (int)floor(layerX0 + 0.5f) + x;
        int lyi = (int)floor(layerY0 + 0.5f) + y;
        int along = vert == 1 ? lyi : lxi;
        int line = vert == 1 ? lxi : lyi;
        int off = (int)(MrdHash01((unsigned int)line, 0x51u, salt) * (float)M);
        int c0 = (int)floor((float)(along - off) / (float)M) * M + off;
        int idx = along - c0;
        float kk[64];
        int ok[64];
        for (int j = 0; j < M; ++j)
        {
            int d = j - idx;
            int tx = vert == 1 ? cx : cx + d;
            int ty = vert == 1 ? cy + d : cy;
            ok[j] = 0;
            kk[j] = 0.0f;
            if (tx >= 0 && ty >= 0 && tx < w && ty < h)
            {
                float4 t = ReadFloat4(src, ty * pitch + tx, is16f);
                float k = MrdGSortKey(t, i1);
                kk[j] = k;
                ok[j] = (t.w > 0.0f && k >= p[0] && k <= p[1]) ? 1 : 0;
            }
        }
        if (ok[idx] == 0) return S;
        int s0 = idx;
        int s1 = idx;
        while (s0 > 0 && ok[s0 - 1] == 1) --s0;
        while (s1 < M - 1 && ok[s1 + 1] == 1) ++s1;
        int n = s1 - s0 + 1;
        int target = i2 == 1 ? n - 1 - (idx - s0) : idx - s0;
        int pick = idx;
        for (int j = s0; j <= s1; ++j)
        {
            int r = 0;
            for (int m = s0; m <= s1; ++m)
                if (kk[m] < kk[j] || (kk[m] == kk[j] && m < j)) ++r;
            if (r == target) pick = j;
        }
        int dd = pick - idx;
        int px = vert == 1 ? cx : cx + dd;
        int py = vert == 1 ? cy + dd : cy;
        return ReadFloat4(src, py * pitch + px, is16f);
    }
    if (op == 38)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float o0 = S.z + (p[15] - S.z) * p[18];
        float o1 = S.y + (p[16] - S.y) * p[18];
        float o2 = S.x + (p[17] - S.x) * p[18];
        float oa = S.w + (1.0f - S.w) * p[18];
        int nl = p[7] > 0.0f ? 2 : 1;
        float gd = p[22];
        for (int l = 0; l < nl; ++l)
        {
            float G = l == 0 ? p[0] : 0.5f * p[0];
            float L = l == 0 ? p[1] : 0.5f * p[1];
            float W = l == 0 ? p[2] : 0.5f * p[2];
            unsigned int ls = salt + (unsigned int)l * 0x9E3779B9u;
            float gxf = floor(lx / G);
            float gyf = floor(ly / G);
            float reach = 0.5f * L + 0.5f * W + 1.0f;
            float bz = -1.0f;
            float bc = 0.0f;
            float br = 0.0f;
            float bg = 0.0f;
            float bb = 0.0f;
            float ba = 0.0f;
            float bu = 0.0f;
            float bv = 0.0f;
            float bnx = 0.0f;
            float bny = 0.0f;
            unsigned int bh = 0u;
            for (int j = -2; j <= 2; ++j)
            {
                for (int i = -2; i <= 2; ++i)
                {
                    unsigned int uc = (unsigned int)(int)(gxf + (float)i);
                    unsigned int vc = (unsigned int)(int)(gyf + (float)j);
                    float sx = (gxf + (float)i + 0.5f + (MrdHash01(uc, vc, ls ^ 0x1u) - 0.5f) * p[3]) * G;
                    float sy = (gyf + (float)j + 0.5f + (MrdHash01(uc, vc, ls ^ 0x2u) - 0.5f) * p[3]) * G;
                    float ox = sx - lx;
                    float oy = sy - ly;
                    if (ox * ox + oy * oy > reach * reach) continue;
                    float z = MrdHash01(uc, vc, ls ^ 0x3u);
                    if (z <= bz) continue;
                    float lr = MrdGLuma(MrdGSampleRel(src, pitch, w, h, cx, cy, ox + gd, oy, edge, is16f)) -
                               MrdGLuma(MrdGSampleRel(src, pitch, w, h, cx, cy, ox - gd, oy, edge, is16f));
                    float lu = MrdGLuma(MrdGSampleRel(src, pitch, w, h, cx, cy, ox, oy + gd, edge, is16f)) -
                               MrdGLuma(MrdGSampleRel(src, pitch, w, h, cx, cy, ox, oy - gd, edge, is16f));
                    float gm = sqrt(lr * lr + lu * lu);
                    if (l == 1 && gm < p[7]) continue;
                    float th = p[5];
                    if (i1 == 0 && gm > 1e-4f) th = atan2(lu, lr) + 1.57079632679f;
                    else if (i1 == 2) th = MrdHash01(uc, vc, ls ^ 0x4u) * 6.28318530718f;
                    th += (MrdHash01(uc, vc, ls ^ 0x5u) - 0.5f) * p[6];
                    float tx = cos(th);
                    float ty = sin(th);
                    float al = -ox * tx - oy * ty;
                    float pe = ox * ty - oy * tx;
                    float da = fabs(al) - 0.5f * L + 0.5f * W;
                    float dac = da > 0.0f ? da : 0.0f;
                    float d = sqrt(dac * dac + pe * pe);
                    float cov = 0.5f * W - d + 0.5f;
                    cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
                    if (cov <= 0.0f) continue;
                    float4 sc = MrdGSampleRel(src, pitch, w, h, cx, cy, ox, oy, edge, is16f);
                    if (sc.w <= 1e-3f) continue;
                    bz = z;
                    bc = cov;
                    br = sc.z;
                    bg = sc.y;
                    bb = sc.x;
                    ba = sc.w;
                    bu = al;
                    bv = pe;
                    bnx = -ty;
                    bny = tx;
                    bh = uc * 0x27D4EB2Du ^ vc;
                }
            }
            if (bz >= 0.0f)
            {
                float var = 1.0f + (MrdHash01(bh, 7u, ls) - 0.5f) * p[10];
                float cr = br * var;
                float cg = bg * var;
                float cb = bb * var;
                if (p[19] > 0.0f)
                {
                    cr = floor(cr * p[19] + 0.5f) / p[19];
                    cg = floor(cg * p[19] + 0.5f) / p[19];
                    cb = floor(cb * p[19] + 0.5f) / p[19];
                }
                float u = bv / W * p[9] * 4.0f;
                float v = bu / (W * 4.0f);
                float n0 = MrdValueNoise01(u, v, 1.0f, ls ^ bh);
                float k = 1.0f + p[8] * (n0 - 0.5f);
                if (p[11] > 0.0f)
                {
                    float n1 = MrdValueNoise01(u + 0.35f, v, 1.0f, ls ^ bh);
                    float lit = (n1 - n0) * 2.0f - bv / W;
                    k += p[11] * lit * (bnx * cos(p[12]) + bny * sin(p[12]));
                }
                cr *= k;
                cg *= k;
                cb *= k;
                float cv = bc;
                if (p[13] > 0.0f)
                {
                    float gr = MrdValueNoise01(lx, ly, 1.5f, salt ^ 0x7F4A7C15u);
                    float pr = p[14] * (1.0f - 0.5f * fabs(2.0f * bv / W));
                    cv *= 1.0f - p[13] * MrdGSmooth(pr - 0.15f, pr + 0.15f, gr);
                }
                o0 += (cr - o0) * cv;
                o1 += (cg - o1) * cv;
                o2 += (cb - o2) * cv;
                oa += (ba - oa) * cv;
            }
        }
        if (p[20] > 0.0f)
        {
            float lr = MrdGLuma(MrdGSampleRel(src, pitch, w, h, cx, cy, 1.0f, 0.0f, edge, is16f)) -
                       MrdGLuma(MrdGSampleRel(src, pitch, w, h, cx, cy, -1.0f, 0.0f, edge, is16f));
            float lu = MrdGLuma(MrdGSampleRel(src, pitch, w, h, cx, cy, 0.0f, 1.0f, edge, is16f)) -
                       MrdGLuma(MrdGSampleRel(src, pitch, w, h, cx, cy, 0.0f, -1.0f, edge, is16f));
            float dk = MrdGSmooth(0.08f, 0.3f, sqrt(lr * lr + lu * lu)) * p[20];
            o0 *= 1.0f - dk;
            o1 *= 1.0f - dk;
            o2 *= 1.0f - dk;
        }
        float4 o;
        o.z = S.z + (o0 - S.z) * p[21];
        o.y = S.y + (o1 - S.y) * p[21];
        o.x = S.x + (o2 - S.x) * p[21];
        o.w = S.w + (oa - S.w) * p[21];
        return o;
    }
    if (op == 39)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float G = p[0];
        float gxf = floor(fx / G);
        float gyf = floor(fy / G);
        float px9[9];
        float py9[9];
        int best = 0;
        float bd = 1e30f;
        for (int j = -1; j <= 1; ++j)
        {
            for (int i = -1; i <= 1; ++i)
            {
                int k = (j + 1) * 3 + (i + 1);
                unsigned int uc = (unsigned int)(int)(gxf + (float)i);
                unsigned int vc = (unsigned int)(int)(gyf + (float)j);
                float sx = (gxf + (float)i + 0.5f + (MrdHash01(uc, vc, salt ^ 0x1u) - 0.5f) * p[1]) * G;
                float sy = (gyf + (float)j + 0.5f + (MrdHash01(uc, vc, salt ^ 0x2u) - 0.5f) * p[1]) * G;
                px9[k] = sx;
                py9[k] = sy;
                float d = (sx - fx) * (sx - fx) + (sy - fy) * (sy - fy);
                if (d < bd)
                {
                    bd = d;
                    best = k;
                }
            }
        }
        float de = 1e30f;
        float enx = 0.0f;
        float eny = 0.0f;
        for (int k = 0; k < 9; ++k)
        {
            if (k == best) continue;
            float dx = px9[k] - px9[best];
            float dy = py9[k] - py9[best];
            float len = sqrt(dx * dx + dy * dy);
            if (len < 1e-4f) continue;
            float nx = dx / len;
            float ny = dy / len;
            float mx = 0.5f * (px9[k] + px9[best]);
            float my = 0.5f * (py9[k] + py9[best]);
            float dd = -((fx - mx) * nx + (fy - my) * ny);
            if (dd < de)
            {
                de = dd;
                enx = nx;
                eny = ny;
            }
        }
        int bi = best % 3 - 1;
        int bj = best / 3 - 1;
        unsigned int ub = (unsigned int)(int)(gxf + (float)bi);
        unsigned int vb = (unsigned int)(int)(gyf + (float)bj);
        float4 sc = MrdGSampleRel(src, pitch, w, h, cx, cy, (px9[best] - fx) / invDsx, (py9[best] - fy) / invDsy, edge, is16f);
        float var = 1.0f + (MrdHash01(ub, vb, salt ^ 0x3u) - 0.5f) * p[9];
        float tex = 1.0f + p[10] * (MrdValueNoise01(fx, fy, G * p[11], salt ^ 0x6A09E667u) - 0.5f);
        float bev = 1.0f - MrdGSmooth(0.0f, p[7], de);
        float shade = 1.0f + p[6] * bev * (enx * cos(p[8]) + eny * sin(p[8]));
        float k = var * tex * shade;
        float gw = p[2] < 2.0f * p[12] ? p[2] / (2.0f * p[12]) : 1.0f;
        float st = 1.0f - (1.0f - MrdGSmooth(0.5f * p[2] - p[12], 0.5f * p[2] + p[12], de)) * gw;
        float o0 = p[3] + (sc.z * k - p[3]) * st;
        float o1 = p[4] + (sc.y * k - p[4]) * st;
        float o2 = p[5] + (sc.x * k - p[5]) * st;
        float oa = S.w + (sc.w - S.w) * st;
        float4 o;
        o.z = S.z + (o0 - S.z) * p[13];
        o.y = S.y + (o1 - S.y) * p[13];
        o.x = S.x + (o2 - S.x) * p[13];
        o.w = S.w + (oa - S.w) * p[13];
        return o;
    }
    if (op == 40)
    {
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        int row = (int)floor(layerY0 + 0.5f) + y;
        int odd = (row & 1) != 0 ? 1 : 0;
        if (odd == i0)
        {
            if (i2 == 1)
            {
                float4 z;
                z.x = 0.0f; z.y = 0.0f; z.z = 0.0f; z.w = 1.0f;
                return z;
            }
            return S;
        }
        float4 U = MrdGTap(src, pitch, w, h, cx, cy - 1, 4, is16f);
        float4 D = MrdGTap(src, pitch, w, h, cx, cy + 1, 4, is16f);
        float lc = MrdGLuma(S);
        float lu = MrdGLuma(U);
        float ld = MrdGLuma(D);
        float comb = (lc - lu) * (lc - ld);
        float m = p[0] <= 0.0f ? 1.0f : MrdGSmooth(p[0], 2.0f * p[0], comb);
        if (i2 == 1)
        {
            float4 mm;
            mm.x = m; mm.y = m; mm.z = m; mm.w = 1.0f;
            return mm;
        }
        if (m <= 0.0f) return S;
        float4 A1 = U;
        float4 B1 = D;
        float wa = 0.5f;
        float wb = 0.5f;
        float ws = 0.0f;
        if (i1 == 1)
        {
            wa = 0.25f;
            wb = 0.25f;
            ws = 0.5f;
        }
        else if (i1 == 2)
        {
            wa = 1.0f;
            wb = 0.0f;
        }
        else
        {
            int bdir = 0;
            float be = 1e30f;
            for (int d = -2; d <= 2; ++d)
            {
                float ev = fabs(MrdGLuma(MrdGTap(src, pitch, w, h, cx + d, cy - 1, 4, is16f)) -
                                MrdGLuma(MrdGTap(src, pitch, w, h, cx - d, cy + 1, 4, is16f))) +
                           0.01f * (float)(d < 0 ? -d : d);
                if (ev < be)
                {
                    be = ev;
                    bdir = d;
                }
            }
            A1 = MrdGTap(src, pitch, w, h, cx + bdir, cy - 1, 4, is16f);
            B1 = MrdGTap(src, pitch, w, h, cx - bdir, cy + 1, 4, is16f);
        }
        float ra = A1.w * wa + B1.w * wb + S.w * ws;
        float rr = 0.0f;
        float rg = 0.0f;
        float rb = 0.0f;
        if (ra > 1e-9f)
        {
            rr = (A1.z * A1.w * wa + B1.z * B1.w * wb + S.z * S.w * ws) / ra;
            rg = (A1.y * A1.w * wa + B1.y * B1.w * wb + S.y * S.w * ws) / ra;
            rb = (A1.x * A1.w * wa + B1.x * B1.w * wb + S.x * S.w * ws) / ra;
        }
        float4 o;
        o.z = S.z + (rr - S.z) * m;
        o.y = S.y + (rg - S.y) * m;
        o.x = S.x + (rb - S.x) * m;
        o.w = S.w + (ra - S.w) * m;
        return o;
    }
    if (op == 41)
    {
        float fx = (layerX0 + (float)x + 0.5f) * invDsx;
        float fy = (layerY0 + (float)y + 0.5f) * invDsy;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float bxf = floor(fx / p[0]);
        float byf = floor(fy / p[0]);
        unsigned int ub = (unsigned int)(int)bxf;
        unsigned int vb = (unsigned int)(int)byf;
        if (MrdHash01(ub, vb, salt) >= p[1]) return S;
        float ccx = (bxf + 0.5f) * p[0];
        float ccy = (byf + 0.5f) * p[0];
        float vx = p[4] + p[6] * (2.0f * MrdValueNoise01(ccx + p[10], ccy, p[7], salt ^ 0x1B873593u) - 1.0f);
        float vy = p[5] + p[6] * (2.0f * MrdValueNoise01(ccx, ccy + p[10], p[7], salt ^ 0x68E31DA4u) - 1.0f);
        float sr = 1.0f + p[9];
        float sb = 1.0f - p[9];
        float4 R0 = MrdGSampleRel(src, pitch, w, h, cx, cy, -vx * sr, -vy * sr, edge, is16f);
        float4 G0 = MrdGSampleRel(src, pitch, w, h, cx, cy, -vx, -vy, edge, is16f);
        float4 B0 = MrdGSampleRel(src, pitch, w, h, cx, cy, -vx * sb, -vy * sb, edge, is16f);
        float r = R0.z;
        float g = G0.y;
        float b = B0.x;
        float al = G0.w;
        if (p[8] > 0.0f)
        {
            float tr = 0.0f;
            float tg = 0.0f;
            float tb = 0.0f;
            float ta = 0.0f;
            for (int k = 0; k < 6; ++k)
            {
                float f = ((float)k + 0.5f) / 6.0f;
                float4 t = MrdGSampleRel(src, pitch, w, h, cx, cy, -vx * f, -vy * f, edge, is16f);
                tr += t.z * t.w;
                tg += t.y * t.w;
                tb += t.x * t.w;
                ta += t.w;
            }
            if (ta > 1e-6f)
            {
                r = r + (tr / ta - r) * p[8];
                g = g + (tg / ta - g) * p[8];
                b = b + (tb / ta - b) * p[8];
            }
            al = al + (ta / 6.0f - al) * p[8];
        }
        float4 o;
        o.z = S.z + (r - S.z) * p[11];
        o.y = S.y + (g - S.y) * p[11];
        o.x = S.x + (b - S.x) * p[11];
        o.w = S.w + (al - S.w) * p[11];
        return o;
    }
    if (op == 44)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float4 S;
        S.x = 0.0f; S.y = 0.0f; S.z = 0.0f; S.w = 0.0f;
        if (i0 != 1) S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float dx = (lx - p[0]) / p[2];
        float dy = (ly - p[1]) / p[2];
        float r2 = dx * dx + dy * dy;
        float r = sqrt(r2);
        float cov = (1.0f - r) * p[2] + 0.5f;
        cov = cov < 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
        float mr = 0.0f;
        float mg = 0.0f;
        float mb = 0.0f;
        if (cov > 0.0f)
        {
            float nx = dx;
            float ny = dy;
            float nz = 0.0f;
            if (r2 < 1.0f)
            {
                nz = sqrt(1.0f - r2);
            }
            else
            {
                nx = dx / r;
                ny = dy / r;
            }
            float fx = nx * p[22] - ny * p[23];
            float fy = nx * p[23] + ny * p[22];
            float fyc = fy < -1.0f ? -1.0f : (fy > 1.0f ? 1.0f : fy);
            float su = atan2(fx, nz) * p[25] + 4096.0f;
            float sv = asin(fyc) * p[25] + 4096.0f;
            float alb = 1.0f;
            float m = MrdFbm01(su, sv, p[25] * 0.9f, salt, 4);
            alb = alb * (1.0f - p[9] * 0.55f * MrdGSmooth(0.48f, 0.62f, m));
            float cr = 0.0f;
            for (int oc = 0; oc < 2; ++oc)
            {
                float C = p[25] * (oc == 0 ? 0.35f : 0.12f);
                float gx = floor(su / C);
                float gy = floor(sv / C);
                unsigned int sl = salt ^ (oc == 0 ? 0x68E31DA4u : 0x1B56C4E9u);
                for (int j = -1; j <= 1; ++j)
                    for (int i = -1; i <= 1; ++i)
                    {
                        unsigned int ux = (unsigned int)(int)(gx + (float)i);
                        unsigned int uy = (unsigned int)(int)(gy + (float)j);
                        if (MrdHash01(ux, uy, sl) >= 0.55f) continue;
                        float ccx = (gx + (float)i + MrdHash01(ux, uy, sl ^ 0x2C1B3C6Du)) * C;
                        float ccy = (gy + (float)j + MrdHash01(ux, uy, sl ^ 0x297A2D39u)) * C;
                        float rc = C * (0.15f + 0.3f * MrdHash01(ux, uy, sl ^ 0x5851F42Du));
                        float ex = su - ccx;
                        float ey = sv - ccy;
                        float d = sqrt(ex * ex + ey * ey);
                        if (d > rc * 1.6f) continue;
                        float q = (d - rc) / (0.18f * rc);
                        cr += 0.35f * exp(-q * q);
                        if (d < rc) cr -= 0.25f * (1.0f - d / rc);
                    }
            }
            alb = alb * (1.0f + p[10] * cr);
            alb = alb * (1.0f + p[11] * 0.35f * (MrdValueNoise01(su, sv, p[25] * 0.03f + 1.0f, salt ^ 0x3C6EF372u) - 0.5f));
            alb = alb > 0.0f ? alb : 0.0f;
            float mu0 = nx * p[3] + ny * p[4] + nz * p[5];
            float m0 = mu0 > 0.0f ? mu0 : 0.0f;
            float L = 2.0f * m0 / (m0 + nz + 0.05f) + p[12] * 0.15f;
            mr = p[6] * alb * L;
            mg = p[7] * alb * L;
            mb = p[8] * alb * L;
            mr = mr + (p[19] - mr) * p[18];
            mg = mg + (p[20] - mg) * p[18];
            mb = mb + (p[21] - mb) * p[18];
        }
        float pa = cov + S.w * (1.0f - cov);
        float ipa = pa > 1e-6f ? 1.0f / pa : 0.0f;
        float4 B;
        B.z = (mr * cov + S.z * S.w * (1.0f - cov)) * ipa;
        B.y = (mg * cov + S.y * S.w * (1.0f - cov)) * ipa;
        B.x = (mb * cov + S.x * S.w * (1.0f - cov)) * ipa;
        B.w = pa;
        float gl = (r > 1.0f ? exp(-(r - 1.0f) * p[2] / p[14]) : 0.0f) * p[13] * 0.5f * (1.0f + p[5]);
        return MrdGLightOver(B, gl * p[15], gl * p[16], gl * p[17], 0);
    }
    if (op == 45)
    {
        unsigned int ix = (unsigned int)(int)floor((layerX0 + (float)x + 0.5f) * invDsx);
        unsigned int iy = (unsigned int)(int)floor((layerY0 + (float)y + 0.5f) * invDsy);
        float ox = MrdHash01(ix, iy, salt) * 2.0f - 1.0f;
        float oy = MrdHash01(ix, iy, salt ^ 0x68E31DA4u) * 2.0f - 1.0f;
        if (i0 == 2)
        {
            float rr = sqrt(MrdHash01(ix, iy, salt ^ 0x2C1B3C6Du));
            float th = (ox * 0.5f + 0.5f) * 6.2831853072f;
            ox = rr * cos(th);
            oy = rr * sin(th);
        }
        int dx = (int)floor(ox * p[0] + 0.5f);
        int dy = (int)floor(oy * p[1] + 0.5f);
        return MrdGTap(src, pitch, w, h, cx + dx, cy + dy, edge, is16f);
    }
    if (op == 43)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        int n = i1 < 2 ? 2 : (i1 > 6 ? 6 : i1);
        float hq = (float)i2 * 0.005f;
        float lg[6];
        float lmin = 1e30f;
        for (int k = 0; k < n; ++k)
        {
            float dx = (lx - p[5 * k]) * invDsx;
            float dy = (ly - p[5 * k + 1]) * invDsy;
            lg[k] = log(dx * dx + dy * dy + 1.0f);
            lmin = lg[k] < lmin ? lg[k] : lmin;
        }
        float sw = 0.0f;
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        for (int k = 0; k < n; ++k)
        {
            float wk = exp(-hq * (lg[k] - lmin));
            sw += wk;
            r += wk * p[5 * k + 2];
            g += wk * p[5 * k + 3];
            b += wk * p[5 * k + 4];
        }
        r = r / sw;
        g = g / sw;
        b = b / sw;
        if (p[31] > 0.0f)
        {
            float dn = (MrdHash01((unsigned int)(int)floor(lx), (unsigned int)(int)floor(ly), 0x2545F491u) - 0.5f) * p[31];
            r += dn;
            g += dn;
            b += dn;
        }
        float opa = p[30];
        if (i3 == 0)
        {
            float oa = S.w * (1.0f - opa) + opa;
            float inv = oa > 1e-6f ? 1.0f / oa : 0.0f;
            o.z = (S.z * S.w * (1.0f - opa) + r * opa) * inv;
            o.y = (S.y * S.w * (1.0f - opa) + g * opa) * inv;
            o.x = (S.x * S.w * (1.0f - opa) + b * opa) * inv;
            o.w = oa;
            return o;
        }
        float br;
        float bg;
        float bb;
        if (i3 == 1)
        {
            br = S.z * r;
            bg = S.y * g;
            bb = S.x * b;
        }
        else if (i3 == 2)
        {
            br = 1.0f - (1.0f - S.z) * (1.0f - r);
            bg = 1.0f - (1.0f - S.y) * (1.0f - g);
            bb = 1.0f - (1.0f - S.x) * (1.0f - b);
        }
        else if (i3 == 3)
        {
            br = S.z + r;
            bg = S.y + g;
            bb = S.x + b;
        }
        else
        {
            br = S.z < 0.5f ? 2.0f * S.z * r : 1.0f - 2.0f * (1.0f - S.z) * (1.0f - r);
            bg = S.y < 0.5f ? 2.0f * S.y * g : 1.0f - 2.0f * (1.0f - S.y) * (1.0f - g);
            bb = S.x < 0.5f ? 2.0f * S.x * b : 1.0f - 2.0f * (1.0f - S.x) * (1.0f - b);
        }
        o.z = S.z + (br - S.z) * opa;
        o.y = S.y + (bg - S.y) * opa;
        o.x = S.x + (bb - S.x) * opa;
        o.w = S.w;
        return o;
    }
    if (op == 42)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        float ex = p[2] - p[0];
        float ey = p[3] - p[1];
        float el2 = ex * ex + ey * ey > 1e-6f ? ex * ex + ey * ey : 1e-6f;
        float el = sqrt(el2);
        float dx = lx - p[0];
        float dy = ly - p[1];
        float t;
        if (i0 == 2)
        {
            t = sqrt(dx * dx + dy * dy) / el;
        }
        else if (i0 == 3)
        {
            t = (atan2(dy, dx) - atan2(ey, ex)) * 0.15915494309189535f;
            t = t - floor(t);
        }
        else if (i0 == 4)
        {
            t = fabs((dx * ex + dy * ey) / el2);
        }
        else if (i0 == 5)
        {
            float u = (dx * ex + dy * ey) / el2;
            float v = (dx * -ey + dy * ex) / el2;
            t = fabs(u) + fabs(v);
        }
        else
        {
            t = (dx * ex + dy * ey) / el2;
        }
        if (i3 == 1)
        {
            t = t - floor(t);
        }
        else if (i3 == 2)
        {
            float m = t - 2.0f * floor(t * 0.5f);
            t = m > 1.0f ? 2.0f - m : m;
        }
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        int n = i1 < 2 ? 2 : (i1 > 6 ? 6 : i1);
        float r = p[4];
        float g = p[5];
        float b = p[6];
        for (int k = 0; k + 1 < n; ++k)
        {
            float t0 = p[4 + 4 * k + 3];
            float t1 = p[4 + 4 * k + 7];
            if (t >= t0)
            {
                float f = t1 - t0 > 1e-6f ? (t - t0) / (t1 - t0) : 1.0f;
                f = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
                if (i2 == 2) f = f * f * (3.0f - 2.0f * f);
                r = p[4 + 4 * k] + (p[8 + 4 * k] - p[4 + 4 * k]) * f;
                g = p[5 + 4 * k] + (p[9 + 4 * k] - p[5 + 4 * k]) * f;
                b = p[6 + 4 * k] + (p[10 + 4 * k] - p[6 + 4 * k]) * f;
            }
        }
        if (p[29] > 0.0f)
        {
            float dn = (MrdHash01((unsigned int)(int)floor(lx), (unsigned int)(int)floor(ly), 0x2545F491u) - 0.5f) * p[29];
            r += dn;
            g += dn;
            b += dn;
        }
        float4 o;
        o.z = S.z + (r - S.z) * p[28];
        o.y = S.y + (g - S.y) * p[28];
        o.x = S.x + (b - S.x) * p[28];
        o.w = S.w + (1.0f - S.w) * p[28];
        return o;
    }
    if (op == 33)
    {
        float lx = layerX0 + (float)x + 0.5f;
        float ly = layerY0 + (float)y + 0.5f;
        float dx = lx - p[0];
        float dy = ly - p[1];
        float r = sqrt(dx * dx + dy * dy);
        float4 S = MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
        int nf = i0 < 1 ? 1 : (i0 > 12 ? 12 : i0);
        float kTau = 6.28318530717958647692f;
        float ring = MrdGSmooth(p[2] * 0.9f, p[2] * 1.1f + 0.5f, r);
        if (ring <= 0.0f) return S;
        float ang = atan2(dy, dx) - p[3];
        float sec = kTau / (float)nf;
        ang = ang - sec * floor(ang / sec);
        float kf = floor((atan2(dy, dx) - p[3]) / sec);
        float fa = p[3] + (kf + 0.5f) * sec;
        float edgeD = ang < sec - ang ? ang : sec - ang;
        float soft = MrdGSmooth(0.0f, p[6] > 1e-4f ? p[6] : 1e-4f, edgeD);
        float ux = cos(fa);
        float uy = sin(fa);
        float dr = p[4] * (1.0f - p[5]);
        float db = p[4] * (1.0f + p[5]);
        float4 R = MrdGSampleRel(src, pitch, w, h, cx, cy, -ux * dr, -uy * dr, edge, is16f);
        float4 G = MrdGSampleRel(src, pitch, w, h, cx, cy, -ux * p[4], -uy * p[4], edge, is16f);
        float4 B = MrdGSampleRel(src, pitch, w, h, cx, cy, -ux * db, -uy * db, edge, is16f);
        float m = ring * soft * p[7];
        o.z = S.z + (R.z - S.z) * m;
        o.y = S.y + (G.y - S.y) * m;
        o.x = S.x + (B.x - S.x) * m;
        o.w = S.w + (G.w - S.w) * m;
        return o;
    }
    return MrdGTap(src, pitch, w, h, cx, cy, edge, is16f);
}

/* Standard gather values — MUST match mrd::MrdGatherValues. */
#define MRD_GATHER_VALUES \
    ((int)(inSrcPitch))((int)(inDstPitch))((int)(in16f))((int)(inSrcW))((int)(inSrcH)) \
    ((int)(inDstW))((int)(inDstH))((int)(inOffX))((int)(inOffY)) \
    ((float)(inLayerX0))((float)(inLayerY0))((float)(inInvDsx))((float)(inInvDsy)) \
    ((int)(inEdge))((int)(inOp))((int)(inI0))((int)(inI1))((int)(inI2))((int)(inI3))((int)(inSalt)) \
    ((float)(inP0))((float)(inP1))((float)(inP2))((float)(inP3))((float)(inP4))((float)(inP5)) \
    ((float)(inP6))((float)(inP7))((float)(inP8))((float)(inP9))((float)(inP10))((float)(inP11)) \
    ((float)(inP12))((float)(inP13))((float)(inP14))((float)(inP15))((float)(inP16)) \
    ((float)(inP17))((float)(inP18))((float)(inP19))((float)(inP20))((float)(inP21)) \
    ((float)(inP22))((float)(inP23))((float)(inP24))((float)(inP25))((float)(inP26)) \
    ((float)(inP27))((float)(inP28))((float)(inP29))((float)(inP30))((float)(inP31))

/* MUST match mrd::MrdSparklesMatteValues. */
#define MRD_SPARKLESMATTE_VALUES \
    MRD_GATHER_VALUES \
    ((int)(inMPitch))((int)(inMW))((int)(inMH))((int)(inMChan))((int)(inMOffX))((int)(inMOffY))

#endif  /* MRD_GATHER_DEVICE_H */
