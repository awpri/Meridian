/* Shared GPU mirror of mrd/kaleido.h (MapKaleido / MapFlyEye / KaleidoFold).
** Keep float expression order identical. Include after mrd_warp_device.h. */
#ifndef MRD_KALEIDO_DEVICE_H
#define MRD_KALEIDO_DEVICE_H

GF_DEVICE_FUNCTION float MrdKaleidoFold(float x)
{
    float m = x + 0.5f - 2.0f * floor((x + 0.5f) * 0.5f);
    float t = m - 1.0f;
    return 0.5f - (t < 0.0f ? -t : t);
}

GF_DEVICE_FUNCTION float2 MrdMapKaleido(float lx, float ly, int mode, float cx, float cy,
                                        float size, float mcos, float msin, float slices,
                                        float inX, float inY, float m00, float m01, float m10,
                                        float m11, float fw, float fh)
{
    float pi = 3.14159265358979324f;
    float sqrt3 = 1.73205080756887729f;
    float dx = lx - cx;
    float dy = ly - cy;
    float qx = (mcos * dx + msin * dy) / size;
    float qy = (-msin * dx + mcos * dy) / size;
    float ox;
    float oy;
    float2 s;
    if (mode == 6)
    {
        float r = sqrt(qx * qx + qy * qy);
        float th = atan2(qx, -qy);
        float u = th / (2.0f * pi) * slices;
        u = u - floor(u);
        float v = 0.5f - MrdKaleidoFold(r - 0.5f);
        float fxo = (u - 0.5f) * fw;
        float fyo = (v - 0.5f) * fh;
        s.x = inX + m00 * fxo + m01 * fyo;
        s.y = inY + m10 * fxo + m11 * fyo;
        return s;
    }
    if (mode == 5)
    {
        float r = sqrt(qx * qx + qy * qy);
        float w = pi / slices;
        float th = atan2(qy, qx);
        th = th < 0.0f ? th + 2.0f * pi : th;
        float k = floor(th / w);
        float ph = th - k * w;
        float kh = k * 0.5f;
        if (kh != floor(kh)) ph = w - ph;
        ox = r * cos(ph);
        oy = r * sin(ph);
    }
    else if (mode == 4)
    {
        float af = qx / 1.5f;
        float bf = (qy - af * (sqrt3 * 0.5f)) / sqrt3;
        float a0 = floor(af);
        float b0 = floor(bf);
        float best = 1e30f;
        float lx0 = 0.0f;
        float ly0 = 0.0f;
        for (int j = 0; j < 2; ++j)
        {
            for (int i = 0; i < 2; ++i)
            {
                float la = a0 + (float)i;
                float lb = b0 + (float)j;
                float px = la * 1.5f;
                float py = la * (sqrt3 * 0.5f) + lb * sqrt3;
                float ex = qx - px;
                float ey = qy - py;
                float d2 = ex * ex + ey * ey;
                if (d2 < best)
                {
                    best = d2;
                    lx0 = px;
                    ly0 = py;
                }
            }
        }
        float ex = qx - lx0;
        float ey = qy - ly0;
        float r = sqrt(best);
        float w = pi / 3.0f;
        float th = atan2(ey, ex);
        th = th < 0.0f ? th + 2.0f * pi : th;
        float k = floor(th / w);
        float ph = th - k * w;
        float kh = k * 0.5f;
        if (kh != floor(kh)) ph = w - ph;
        ox = r * cos(ph) - 0.5f;
        oy = r * sin(ph) - sqrt3 / 6.0f;
    }
    else
    {
        if (mode == 2)
        {
            float h = 0.70710678118654752f;
            float ux = (qx + qy) * h;
            float uy = (qy - qx) * h;
            float fx = MrdKaleidoFold(ux);
            float fy = MrdKaleidoFold(uy);
            ox = (fx - fy) * h;
            oy = (fx + fy) * h;
        }
        else
        {
            ox = MrdKaleidoFold(qx);
            oy = MrdKaleidoFold(qy);
            if (mode == 3)
            {
                float ax = ox < 0.0f ? -ox : ox;
                float ay = oy < 0.0f ? -oy : oy;
                ox = ax > ay ? ax : ay;
                oy = ax > ay ? ay : ax;
            }
        }
    }
    float bx = (mcos * ox - msin * oy) * size;
    float by = (msin * ox + mcos * oy) * size;
    s.x = inX + m00 * bx + m01 * by;
    s.y = inY + m10 * bx + m11 * by;
    return s;
}

GF_DEVICE_FUNCTION float2 MrdMapFlyEye(float lx, float ly, int mode, float cx, float cy, float cw,
                                       float ch, float invZoom, float follow, float inX,
                                       float inY, float radius, int background)
{
    float sqrt3 = 1.73205080756887729f;
    float dx = lx - cx;
    float dy = ly - cy;
    float ccx;
    float ccy;
    float2 o;
    if (mode == 1)
    {
        ccx = (floor(dx / cw) + 0.5f) * cw;
        ccy = (floor(dy / ch) + 0.5f) * ch;
    }
    else
    {
        float s = cw;
        float bf = dy / (s * sqrt3 * 0.5f);
        float af = (dx - bf * s * 0.5f) / s;
        float a0 = floor(af);
        float b0 = floor(bf);
        float best = 1e30f;
        ccx = 0.0f;
        ccy = 0.0f;
        for (int j = 0; j < 2; ++j)
        {
            for (int i = 0; i < 2; ++i)
            {
                float la = a0 + (float)i;
                float lb = b0 + (float)j;
                float px = la * s + lb * s * 0.5f;
                float py = lb * s * sqrt3 * 0.5f;
                float ex = dx - px;
                float ey = dy - py;
                float d2 = ex * ex + ey * ey;
                if (d2 < best)
                {
                    best = d2;
                    ccx = px;
                    ccy = py;
                }
            }
        }
        if (mode == 3 && best > (radius * s) * (radius * s))
        {
            if (background == 2)
            {
                o.x = lx;
                o.y = ly;
            }
            else
            {
                o.x = 1.0e30f;  /* mrd::kWarpOutside */
                o.y = 1.0e30f;
            }
            return o;
        }
    }
    float ex = dx - ccx;
    float ey = dy - ccy;
    float bx = inX + (cx + ccx - inX) * follow;
    float by = inY + (cy + ccy - inY) * follow;
    o.x = bx + ex * invZoom;
    o.y = by + ey * invZoom;
    return o;
}

#endif  /* MRD_KALEIDO_DEVICE_H */
