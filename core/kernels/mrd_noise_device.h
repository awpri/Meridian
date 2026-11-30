/* Shared single-source GPU noise: BIT-IDENTICAL mirror of
** core/include/mrd/noise.h (Hash32/Hash01/TriNoise/ValueNoiseTri) — 32-bit
** integer ops only, so CPU and every backend agree exactly. Keep all three
** locations in sync (noise.h, this header). Include from inside a
** GF_DEVICE_TARGET_DEVICE block, after KernelCore.h.
*/
#ifndef MRD_NOISE_DEVICE_H
#define MRD_NOISE_DEVICE_H

GF_DEVICE_FUNCTION unsigned int MrdHash32(unsigned int x, unsigned int y, unsigned int salt)
{
    unsigned int h = x * 0x8DA6B343u ^ y * 0xD8163841u ^ salt * 0xCB1AB31Fu;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return h;
}

GF_DEVICE_FUNCTION float MrdHash01(unsigned int x, unsigned int y, unsigned int salt)
{
    return (float)MrdHash32(x, y, salt) * (1.0f / 4294967296.0f);
}

GF_DEVICE_FUNCTION float MrdTriNoise(int x, int y, unsigned int salt)
{
    return MrdHash01((unsigned int)x, (unsigned int)y, salt) +
           MrdHash01((unsigned int)x, (unsigned int)y, salt ^ 0x9E3779B9u) - 1.0f;
}

GF_DEVICE_FUNCTION float MrdValueNoiseTri(float fx, float fy, float cell, unsigned int salt)
{
    if (cell <= 1.001f)
    {
        return MrdTriNoise((int)floor(fx), (int)floor(fy), salt);
    }
    float lx = fx / cell;
    float ly = fy / cell;
    float x0f = floor(lx);
    float y0f = floor(ly);
    int x0 = (int)x0f;
    int y0 = (int)y0f;
    float tx = lx - x0f;
    float ty = ly - y0f;
    float n00 = MrdTriNoise(x0, y0, salt);
    float n10 = MrdTriNoise(x0 + 1, y0, salt);
    float n01 = MrdTriNoise(x0, y0 + 1, salt);
    float n11 = MrdTriNoise(x0 + 1, y0 + 1, salt);
    float a = n00 + (n10 - n00) * tx;
    float b = n01 + (n11 - n01) * tx;
    return a + (b - a) * ty;
}

GF_DEVICE_FUNCTION float MrdValueNoise01(float fx, float fy, float cell, unsigned int salt)
{
    float lx = fx / cell;
    float ly = fy / cell;
    float x0f = floor(lx);
    float y0f = floor(ly);
    int x0 = (int)x0f;
    int y0 = (int)y0f;
    float tx = lx - x0f;
    float ty = ly - y0f;
    tx = tx * tx * (3.0f - 2.0f * tx);
    ty = ty * ty * (3.0f - 2.0f * ty);
    float n00 = MrdHash01((unsigned int)x0, (unsigned int)y0, salt);
    float n10 = MrdHash01((unsigned int)(x0 + 1), (unsigned int)y0, salt);
    float n01 = MrdHash01((unsigned int)x0, (unsigned int)(y0 + 1), salt);
    float n11 = MrdHash01((unsigned int)(x0 + 1), (unsigned int)(y0 + 1), salt);
    float a = n00 + (n10 - n00) * tx;
    float b = n01 + (n11 - n01) * tx;
    return a + (b - a) * ty;
}

GF_DEVICE_FUNCTION float MrdFbm01(float fx, float fy, float cell, unsigned int salt,
                                  int octaves)
{
    float sum = 0.0f;
    float amp = 1.0f;
    float norm = 0.0f;
    float c = cell;
    for (int i = 0; i < octaves; ++i)
    {
        sum += MrdValueNoise01(fx, fy, c, salt + (unsigned int)i * 0x9E3779B9u) * amp;
        norm += amp;
        amp *= 0.5f;
        c *= 0.5f;
    }
    return sum / norm;
}

/* Worley F1 (nearest feature distance, cell units). metric: 1 Euclidean,
** 2 Chebyshev (square), 3 L1 (diamond) — ternary abs/max only (portable). */
GF_DEVICE_FUNCTION float MrdCellularF1(float fx, float fy, float cell, unsigned int salt,
                                       int metric)
{
    float lx = fx / cell;
    float ly = fy / cell;
    int x0 = (int)floor(lx);
    int y0 = (int)floor(ly);
    float d1 = 1e9f;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
        {
            int cx = x0 + i;
            int cy = y0 + j;
            float jx = MrdHash01((unsigned int)cx, (unsigned int)cy, salt);
            float jy = MrdHash01((unsigned int)cx, (unsigned int)cy, salt ^ 0x51ED2701u);
            float dx = ((float)cx + jx) - lx;
            float dy = ((float)cy + jy) - ly;
            float ax = dx < 0.0f ? -dx : dx;
            float ay = dy < 0.0f ? -dy : dy;
            float d = metric == 2 ? (ax > ay ? ax : ay)
                    : metric == 3 ? ax + ay
                                  : sqrt(dx * dx + dy * dy);
            d1 = d < d1 ? d : d1;
        }
    return d1;
}

/* Worley edge distance F2 - F1 (cell units), same metric options. */
GF_DEVICE_FUNCTION float MrdCellularEdge(float fx, float fy, float cell, unsigned int salt,
                                         int metric)
{
    float lx = fx / cell;
    float ly = fy / cell;
    int x0 = (int)floor(lx);
    int y0 = (int)floor(ly);
    float d1 = 1e9f;
    float d2 = 1e9f;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
        {
            int cx = x0 + i;
            int cy = y0 + j;
            float jx = MrdHash01((unsigned int)cx, (unsigned int)cy, salt);
            float jy = MrdHash01((unsigned int)cx, (unsigned int)cy, salt ^ 0x51ED2701u);
            float dx = ((float)cx + jx) - lx;
            float dy = ((float)cy + jy) - ly;
            float ax = dx < 0.0f ? -dx : dx;
            float ay = dy < 0.0f ? -dy : dy;
            float d = metric == 2 ? (ax > ay ? ax : ay)
                    : metric == 3 ? ax + ay
                                  : sqrt(dx * dx + dy * dy);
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
    return d2 - d1;
}

#endif  /* MRD_NOISE_DEVICE_H */
