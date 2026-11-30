/* Shared GPU mirror of stabilization v1 / v2 (mrd/stabilize.h, core/src/stabilize.cpp):
** MrdStabSad (one thread per candidate offset: the integer SAD of 8-bit
** premultiplied luma over the sample grid, stored exactly as a float; v2:
** the four quarter sums in the four channels), MrdStabPick (one thread:
** scan-order argmin + the integer Lucas-Kanade sub-pixel step on
** 3x3-averaged q -> pixel k of the D world: (dx, dy, weight, 0); v2: also
** each quarter's (dx, dy, weight, texture) at n + 4k + q), MrdStabFit (one
** thread: the path (mx, my, A, B) -> the 1 x 1 P world), MrdStabApply (the
** current frame resampled onto the smoothed path). Same statements, same
** order as the CPU. Needs mrd_warp_device.h (MrdWarpSample).
** Analyzed motion source (mrd::StabArgs::preset): MrdStabSig (one thread per
** cell of the current frame's 4 x 4 signature -> the 16 codes in a 16 x 1 G
** world) lets MrdStabSad / MrdStabPick / MrdStabFit tell on the device whether
** the frame still matches the signature the analysis stored (MrdStabSigOk =
** mrd::StabSigMatch): then the SAD tables are not computed (MrdStabSad writes
** the sentinel -1 and MrdStabPick skips on it) and MrdStabFit writes the
** analysed path instead of the fitted one; a frame that no longer matches runs
** the live match as before. */
#ifndef MRD_STAB_DEVICE_H
#define MRD_STAB_DEVICE_H

GF_DEVICE_FUNCTION int MrdStabQ(float4 c)
{
    float v = (0.2126f * c.z + 0.7152f * c.y + 0.0722f * c.x) * c.w;
    v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    return (int)(v * 255.0f + 0.5f);
}

GF_DEVICE_FUNCTION int MrdStabTapQ(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, bool is16f, int ix, int iy)
{
    if (w <= 0 || ix < 0 || iy < 0 || ix >= w || iy >= h) return 0;
    return MrdStabQ(ReadFloat4(img, iy * pitch + ix, is16f));
}

GF_DEVICE_FUNCTION int MrdStabTapQ3(GF_PTR_READ_ONLY(float4) img, int pitch, int w, int h, bool is16f, int ix, int iy)
{
    int s = 0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) s += MrdStabTapQ(img, pitch, w, h, is16f, ix + i, iy + j);
    return (s + 4) / 9;
}

GF_DEVICE_FUNCTION int MrdStabGridPos(int i, int g, int len, int r) { return r + ((2 * i + 1) * (len - 2 * r)) / (2 * g); }

/* Mirrors mrd::StabSigCompute for one cell (cell = cj * 4 + ci): the mean 8-bit luma of 16 x 16 taps, as the code
** min(15, sum / 4096). Integer arithmetic, the taps are the matcher's (MrdStabTapQ). */
GF_DEVICE_FUNCTION int MrdStabSigCell(GF_PTR_READ_ONLY(float4) cur, int cpitch, int cw, int ch, bool is16f, int lw,
                                      int lh, int cx0, int cy0, int cell)
{
    int ci = cell & 3;
    int cj = cell >> 2;
    int sum = 0;
    for (int sj = 0; sj < 16; ++sj)
    {
        int py = ((2 * (cj * 16 + sj) + 1) * lh) / 128;
        for (int si = 0; si < 16; ++si)
        {
            int px = ((2 * (ci * 16 + si) + 1) * lw) / 128;
            sum += MrdStabTapQ(cur, cpitch, cw, ch, is16f, px - cx0, py - cy0);
        }
    }
    int code = sum >> 12;
    return code > 15 ? 15 : code;
}

/* Mirrors mrd::StabSigMatch: the 16 codes MrdStabSig wrote (pixel c, .x) against the stored signature, its 8 bytes as
** two little-endian ints (nibble c of sigLo / sigHi = cell c / 8 + c). */
GF_DEVICE_FUNCTION int MrdStabSigOk(GF_PTR_READ_ONLY(float4) g, bool is16f, int sigLo, int sigHi)
{
    /* = mrd::StabSigMatch: the absolute rule, then the gain / offset fit (see core/src/stabilize.cpp). */
    int ca[16];
    int cb[16];
    int excess = 0;
    int worst = 0;
    for (int cell = 0; cell < 16; ++cell)
    {
        ca[cell] = (int)(ReadFloat4(g, cell, is16f).x + 0.5f);
        cb[cell] = (cell < 8 ? (sigLo >> (4 * cell)) : (sigHi >> (4 * (cell - 8)))) & 15;
        int d = ca[cell] > cb[cell] ? ca[cell] - cb[cell] : cb[cell] - ca[cell];
        worst = d > worst ? d : worst;
        if (d > 1) excess += d - 1;
    }
    if (excess <= 3 && worst <= 3) return 1;
    int sa = 0;
    int sb = 0;
    int saa = 0;
    int sbb = 0;
    int sab = 0;
    for (int i = 0; i < 16; ++i)
    {
        sa += ca[i];
        sb += cb[i];
        saa += ca[i] * ca[i];
        sbb += cb[i] * cb[i];
        sab += ca[i] * cb[i];
    }
    int va = 16 * saa - sa * sa;
    int vb = 16 * sbb - sb * sb;
    int cov = 16 * sab - sa * sb;
    if (va < 256 || vb < 256) return 0;
    if (2 * cov < va || cov > 2 * va) return 0;
    int unit = 16 * va;
    int ex = 0;
    for (int i = 0; i < 16; ++i)
    {
        int r = va * (16 * cb[i] - sb) - cov * (16 * ca[i] - sa);
        int d = r < 0 ? -r : r;
        if (d > 3 * unit) return 0;
        if (d > unit) ex += d - unit;
    }
    return ex <= 3 * unit ? 1 : 0;
}

/* Does this render use the analysed path? (preset given, and - when the signature is checked - the frame matches.) */
GF_DEVICE_FUNCTION int MrdStabUsePreset(GF_PTR_READ_ONLY(float4) g, bool is16f, int preset, int sigCheck, int sigLo,
                                        int sigHi)
{
    if (preset == 0) return 0;
    if (sigCheck == 0) return 1;
    return MrdStabSigOk(g, is16f, sigLo, sigHi);
}

/* S(dx, dy): current (0,0) at layer (cx0, cy0), frame (0,0) at (fx0, fy0). */
GF_DEVICE_FUNCTION float MrdStabSadAt(GF_PTR_READ_ONLY(float4) cur, int cpitch, int cw, int ch,
                                      GF_PTR_READ_ONLY(float4) frm, int fpitch, int fw, int fh, bool is16f,
                                      int gx, int gy, int lw, int lh, int r, int cx0, int cy0, int fx0, int fy0,
                                      int dx, int dy)
{
    int s = 0;
    for (int j = 0; j < gy; ++j)
    {
        int py = MrdStabGridPos(j, gy, lh, r);
        for (int i = 0; i < gx; ++i)
        {
            int px = MrdStabGridPos(i, gx, lw, r);
            int qc = MrdStabTapQ(cur, cpitch, cw, ch, is16f, px - cx0, py - cy0);
            int qf = MrdStabTapQ(frm, fpitch, fw, fh, is16f, px + dx - fx0, py + dy - fy0);
            s += qc > qf ? qc - qf : qf - qc;
        }
    }
    return (float)s;
}

/* v2: the four quarter tables at once — quarter q = (j >= gy / 2) * 2 +
** (i >= gx / 2) in channel q (.x .y .z .w). */
GF_DEVICE_FUNCTION float4 MrdStabSad4At(GF_PTR_READ_ONLY(float4) cur, int cpitch, int cw, int ch,
                                        GF_PTR_READ_ONLY(float4) frm, int fpitch, int fw, int fh, bool is16f,
                                        int gx, int gy, int lw, int lh, int r, int cx0, int cy0, int fx0, int fy0,
                                        int dx, int dy)
{
    int s0 = 0;
    int s1 = 0;
    int s2 = 0;
    int s3 = 0;
    for (int j = 0; j < gy; ++j)
    {
        int py = MrdStabGridPos(j, gy, lh, r);
        for (int i = 0; i < gx; ++i)
        {
            int px = MrdStabGridPos(i, gx, lw, r);
            int qc = MrdStabTapQ(cur, cpitch, cw, ch, is16f, px - cx0, py - cy0);
            int qf = MrdStabTapQ(frm, fpitch, fw, fh, is16f, px + dx - fx0, py + dy - fy0);
            int e = qc > qf ? qc - qf : qf - qc;
            int q = (j >= gy / 2 ? 2 : 0) + (i >= gx / 2 ? 1 : 0);
            if (q == 0) s0 += e;
            else if (q == 1) s1 += e;
            else if (q == 2) s2 += e;
            else s3 += e;
        }
    }
    float4 o;
    o.x = (float)s0;
    o.y = (float)s1;
    o.z = (float)s2;
    o.w = (float)s3;
    return o;
}

/* An S world entry: .x (1 region); v2 (4): the whole grid (q < 0: the exact
** integer sum of the quarters) or quarter q. */
GF_DEVICE_FUNCTION float MrdStabTable(float4 v, int regions, int q)
{
    if (regions != 4) return v.x;
    if (q < 0) return v.x + v.y + v.z + v.w;
    return q == 0 ? v.x : (q == 1 ? v.y : (q == 2 ? v.z : v.w));
}

/* Mirrors mrd::StabPick + mrd::StabRefine: the scan-order integer minimum of
** the S world ((2r + 1)^2, see MrdStabTable), then (subpixel) the integer
** Lucas-Kanade step about it over grid columns [i0, i1) x rows [j0, j1) ->
** (dx, dy, weight, 0); a quarter (q >= 0) always takes the sums, for its
** texture in .w. */
GF_DEVICE_FUNCTION float4 MrdStabPickAt(GF_PTR_READ_ONLY(float4) cur, int cpitch, int cw, int ch,
                                        GF_PTR_READ_ONLY(float4) frm, int fpitch, int fw, int fh,
                                        GF_PTR_READ_ONLY(float4) sad, int spitch, bool is16f, int gx, int gy,
                                        int lw, int lh, int r, int cx0, int cy0, int fx0, int fy0, int subpixel,
                                        float wt, int regions, int q, int i0, int i1, int j0, int j1)
{
    int n = 2 * r + 1;
    int bi = r;
    int bj = r;
    float best = MrdStabTable(ReadFloat4(sad, r * spitch + r, is16f), regions, q) + 1.0f;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i)
        {
            float s = MrdStabTable(ReadFloat4(sad, j * spitch + i, is16f), regions, q);
            if (s < best)
            {
                best = s;
                bi = i;
                bj = j;
            }
        }
    int dx = bi - r;
    int dy = bj - r;
    float x = 0.0f;
    float y = 0.0f;
    float tex = 0.0f;
    if (subpixel != 0 || q >= 0)
    {
        int sa = 0;
        int sb = 0;
        int sc = 0;
        int su = 0;
        int sv = 0;
        for (int j = j0; j < j1; ++j)
        {
            int py = MrdStabGridPos(j, gy, lh, r);
            for (int i = i0; i < i1; ++i)
            {
                int px = MrdStabGridPos(i, gx, lw, r);
                int qc = MrdStabTapQ3(cur, cpitch, cw, ch, is16f, px - cx0, py - cy0);
                int tx = px + dx - fx0;
                int ty = py + dy - fy0;
                int e = MrdStabTapQ3(frm, fpitch, fw, fh, is16f, tx, ty) - qc;
                int ggx = MrdStabTapQ3(frm, fpitch, fw, fh, is16f, tx + 1, ty) -
                          MrdStabTapQ3(frm, fpitch, fw, fh, is16f, tx - 1, ty);
                int ggy = MrdStabTapQ3(frm, fpitch, fw, fh, is16f, tx, ty + 1) -
                          MrdStabTapQ3(frm, fpitch, fw, fh, is16f, tx, ty - 1);
                sa += ggx * ggx;
                sb += ggx * ggy;
                sc += ggy * ggy;
                su += ggx * e;
                sv += ggy * e;
            }
        }
        float fa = (float)sa;
        float fb = (float)sb;
        float fc = (float)sc;
        float fu = (float)su;
        float fv = (float)sv;
        float det = fa * fc - fb * fb;
        float tr = fa + fc;
        if (subpixel != 0 && tr > 0.0f && det > 0.01f * tr * tr)
        {
            x = 2.0f * (fb * fv - fc * fu) / det;
            y = 2.0f * (fb * fu - fa * fv) / det;
            x = x < -1.0f ? -1.0f : (x > 1.0f ? 1.0f : x);
            y = y < -1.0f ? -1.0f : (y > 1.0f ? 1.0f : y);
        }
        float dd = (fa - fc) * (fa - fc) + 4.0f * fb * fb;
        float lmin = 0.5f * (tr - sqrt(dd));
        tex = lmin > 0.0f ? lmin : 0.0f;
    }
    float4 o;
    o.x = (float)dx + x;
    o.y = (float)dy + y;
    o.z = wt;
    o.w = q >= 0 ? tex : 0.0f;
    return o;
}

GF_DEVICE_FUNCTION float MrdStabSmooth(float e0, float e1, float x)
{
    float k = (x - e0) / (e1 - e0);
    k = k < 0.0f ? 0.0f : (k > 1.0f ? 1.0f : k);
    return k * k * (3.0f - 2.0f * k);
}

/* Mirrors mrd::StabQuarterCenter along one axis: half h (0 / 1) of g grid
** points on a side of len px -> its mean position from the side's center. */
GF_DEVICE_FUNCTION float MrdStabQuarterMid(int h, int g, int len, int r)
{
    int i0 = h * (g / 2);
    int i1 = h == 0 ? g / 2 : g;
    float s = 0.0f;
    for (int i = i0; i < i1; ++i) s += (float)MrdStabGridPos(i, g, len, r);
    return s / (float)(i1 - i0) - (float)len * 0.5f;
}

/* Mirrors mrd::StabFitTurn: quarters' D entries e0..e3 (dx, dy, _, texture),
** centers (QX, QY) (channel q), whole-frame shift (tx, ty) -> (a, b, 0, 0). */
GF_DEVICE_FUNCTION float4 MrdStabFitTurn(float4 e0, float4 e1, float4 e2, float4 e3, float4 QX, float4 QY, float L,
                                         float tx, float ty)
{
    float dx[4];
    float dy[4];
    float tex[4];
    float X[4];
    float Y[4];
    dx[0] = e0.x;
    dx[1] = e1.x;
    dx[2] = e2.x;
    dx[3] = e3.x;
    dy[0] = e0.y;
    dy[1] = e1.y;
    dy[2] = e2.y;
    dy[3] = e3.y;
    tex[0] = e0.w;
    tex[1] = e1.w;
    tex[2] = e2.w;
    tex[3] = e3.w;
    X[0] = QX.x;
    X[1] = QX.y;
    X[2] = QX.z;
    X[3] = QX.w;
    Y[0] = QY.x;
    Y[1] = QY.y;
    Y[2] = QY.z;
    Y[3] = QY.w;
    float tmax = 0.0f;
    for (int q = 0; q < 4; ++q) tmax = tex[q] > tmax ? tex[q] : tmax;
    float w[4];
    for (int q = 0; q < 4; ++q) w[q] = tmax > 0.0f ? tex[q] / tmax : 0.0f;
    float lo1 = 1e30f;
    float lo2 = 1e30f;
    for (int q = 0; q < 4; ++q)
    {
        if (w[q] < lo1)
        {
            lo2 = lo1;
            lo1 = w[q];
        }
        else if (w[q] < lo2)
        {
            lo2 = w[q];
        }
    }
    float sxx = 0.0f;
    float sa = 0.0f;
    float sb = 0.0f;
    float sw = 0.0f;
    for (int q = 0; q < 4; ++q)
    {
        float ex = dx[q] - tx;
        float ey = dy[q] - ty;
        sxx += w[q] * (X[q] * X[q] + Y[q] * Y[q]);
        sa += w[q] * (X[q] * ex + Y[q] * ey);
        sb += w[q] * (X[q] * ey - Y[q] * ex);
        sw += w[q];
    }
    float fa = sxx > 1e-6f ? sa / sxx : 0.0f;
    float fb = sxx > 1e-6f ? sb / sxx : 0.0f;
    fa = fa < -0.25f ? -0.25f : (fa > 0.25f ? 0.25f : fa);
    fb = fb < -0.25f ? -0.25f : (fb > 0.25f ? 0.25f : fb);
    float spread = 0.0f;
    float rr = 0.0f;
    float lever = 1e30f;
    for (int q = 0; q < 4; ++q)
    {
        float mx = fa * X[q] - fb * Y[q];
        float my = fb * X[q] + fa * Y[q];
        float m2 = mx * mx + my * my;
        spread = m2 > spread ? m2 : spread;
        float px = mx - (dx[q] - tx);
        float py = my - (dy[q] - ty);
        rr += w[q] * (px * px + py * py);
        float lq = sqrt(X[q] * X[q] + Y[q] * Y[q]) / L;
        lever = lq < lever ? lq : lever;
    }
    float rms = sqrt(sw > 1e-6f ? rr / sw : 0.0f);
    float g = MrdStabSmooth(0.05f, 0.2f, lo2) * MrdStabSmooth(0.15f, 0.35f, sqrt(spread)) *
              MrdStabSmooth(0.15f, 0.3f, lever) * (1.0f - MrdStabSmooth(0.5f, 1.5f, rms));
    float4 o;
    o.x = fa * g;
    o.y = fb * g;
    o.z = 0.0f;
    o.w = 0.0f;
    return o;
}

/* Mirrors mrd::StabPath (+ v2: mrd::StabPathTurn over the per-frame
** StabFitTurn) from the D world -> (mx, my, A, B). */
GF_DEVICE_FUNCTION float4 MrdStabFitPath(GF_PTR_READ_ONLY(float4) dw, bool is16f, int n, int regions, int gx, int gy,
                                         int lw, int lh, int r, float curWt, float amount, float maxCorr)
{
    float sx = 0.0f;
    float sy = 0.0f;
    float sw = curWt;
    for (int k = 0; k < n; ++k)
    {
        float4 d = ReadFloat4(dw, k, is16f);
        if (d.z == 0.0f) continue;
        sx += d.z * d.x;
        sy += d.z * d.y;
        sw += d.z;
    }
    float mx = sw > 1e-6f ? sx / sw : 0.0f;
    float my = sw > 1e-6f ? sy / sw : 0.0f;
    mx = mx * amount;
    my = my * amount;
    float len = sqrt(mx * mx + my * my);
    if (len > maxCorr && len > 0.0f)
    {
        float s = maxCorr / len;
        mx = mx * s;
        my = my * s;
    }
    float A = 0.0f;
    float B = 0.0f;
    if (regions == 4)
    {
        float hx = (float)lw * 0.5f;
        float hy = (float)lh * 0.5f;
        float4 QX;
        float4 QY;
        QX.x = MrdStabQuarterMid(0, gx, lw, r);
        QX.y = MrdStabQuarterMid(1, gx, lw, r);
        QX.z = QX.x;
        QX.w = QX.y;
        QY.x = MrdStabQuarterMid(0, gy, lh, r);
        QY.y = QY.x;
        QY.z = MrdStabQuarterMid(1, gy, lh, r);
        QY.w = QY.z;
        float L = sqrt(hx * hx + hy * hy);
        float sa = 0.0f;
        float sb = 0.0f;
        float tw = curWt;
        for (int k = 0; k < n; ++k)
        {
            float4 d = ReadFloat4(dw, k, is16f);
            if (d.z == 0.0f) continue;
            float4 t = MrdStabFitTurn(ReadFloat4(dw, n + 4 * k, is16f), ReadFloat4(dw, n + 4 * k + 1, is16f),
                                      ReadFloat4(dw, n + 4 * k + 2, is16f), ReadFloat4(dw, n + 4 * k + 3, is16f),
                                      QX, QY, L, d.x, d.y);
            sa += d.z * t.x;
            sb += d.z * t.y;
            tw += d.z;
        }
        A = (tw > 1e-6f ? sa / tw : 0.0f) * amount;
        B = (tw > 1e-6f ? sb / tw : 0.0f) * amount;
    }
    float4 o;
    o.x = mx;
    o.y = my;
    o.z = A;
    o.w = B;
    return o;
}

/* Mirrors the resample of mrd::StabRender at dst (x, y) on the path P =
** (mx, my, A, B) (MrdStabFit). */
GF_DEVICE_FUNCTION float4 MrdStabApplyPixel(GF_PTR_READ_ONLY(float4) cur, int cpitch, int cw, int ch,
                                            GF_PTR_READ_ONLY(float4) pw, bool is16f, float zoom, int edge, int lw,
                                            int lh, float layerX0, float layerY0, int cx0, int cy0, int x, int y)
{
    float4 p = ReadFloat4(pw, 0, is16f);
    float mx = p.x;
    float my = p.y;
    float A = p.z;
    float B = p.w;
    float hx = (float)lw * 0.5f;
    float hy = (float)lh * 0.5f;
    float iz = zoom > 1e-3f ? 1.0f / zoom : 1000.0f;
    float ia = 1.0f + A;
    float idet = 1.0f / (ia * ia + B * B);
    float lx = layerX0 + (float)x + 0.5f;
    float ly = layerY0 + (float)y + 0.5f;
    float qx;
    float qy;
    if (A == 0.0f && B == 0.0f)
    {
        qx = hx + (lx - hx) * iz - mx;
        qy = hy + (ly - hy) * iz - my;
    }
    else
    {
        float ex = (lx - hx) * iz - mx;
        float ey = (ly - hy) * iz - my;
        qx = hx + (ia * ex + B * ey) * idet;
        qy = hy + (ia * ey - B * ex) * idet;
    }
    return MrdWarpSample(cur, cpitch, cw, ch, qx - (float)cx0, qy - (float)cy0, edge, is16f);
}

/* MUST match mrd::MrdStabValues (MrdStabSad / MrdStabPick) / MrdStabFitValues /
** MrdStabSigValues / MrdStabApplyValues. */
#define MRD_STAB_VALUES \
    ((int)(inCurPitch))((int)(inFrmPitch))((int)(inSadPitch))((int)(inDPitch))((int)(in16f))((int)(inCurW)) \
    ((int)(inCurH))((int)(inFrmW))((int)(inFrmH))((int)(inR))((int)(inGx))((int)(inGy))((int)(inLw))((int)(inLh)) \
    ((int)(inCx0))((int)(inCy0))((int)(inFx0))((int)(inFy0))((int)(inSubpixel))((int)(inK))((int)(inValid)) \
    ((int)(inRegions))((int)(inQ))((int)(inI0))((int)(inI1))((int)(inJ0))((int)(inJ1)) \
    ((int)(inPreset))((int)(inSigCheck))((int)(inSigLo))((int)(inSigHi))((float)(inWt))

#define MRD_STABFIT_VALUES \
    ((int)(in16f))((int)(inN))((int)(inRegions))((int)(inGx))((int)(inGy))((int)(inLw))((int)(inLh))((int)(inR)) \
    ((int)(inPreset))((int)(inSigCheck))((int)(inSigLo))((int)(inSigHi)) \
    ((float)(inCurWt))((float)(inAmount))((float)(inMaxCorr))((float)(inPmx))((float)(inPmy))((float)(inPa))((float)(inPb))

#define MRD_STABSIG_VALUES \
    ((int)(inCurPitch))((int)(in16f))((int)(inCurW))((int)(inCurH))((int)(inLw))((int)(inLh))((int)(inCx0))((int)(inCy0))

#define MRD_STABAPPLY_VALUES \
    ((int)(inCurPitch))((int)(inDstPitch))((int)(in16f))((int)(inCurW))((int)(inCurH))((int)(inDstW)) \
    ((int)(inDstH))((int)(inEdge))((int)(inLw))((int)(inLh))((int)(inCx0))((int)(inCy0))((float)(inZoom)) \
    ((float)(inLayerX0))((float)(inLayerY0))

#endif  /* MRD_STAB_DEVICE_H */
