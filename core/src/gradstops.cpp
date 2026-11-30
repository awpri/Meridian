// mrd_core: multi-stop gradients — model, flat / text codecs, interpolation (see
// mrd/gradstops.h for the format and the interpolation contract). The render
// engine is gradstops_render.cpp.
#include "mrd/gradstops.h"

#include <cmath>
#include <cstring>
#include <limits>


namespace mrd {

static_assert(std::numeric_limits<float>::is_iec559, "the flat format stores IEEE-754 binary32");

namespace {

float Clamp01(float v) {
    if (!(v >= 0.f)) return 0.f;  // also NaN
    return v > 1.f ? 1.f : v;
}

void FillTail(GradStops& g) {
    for (int i = g.n; i < kMaxGradStops; ++i) g.s[i] = g.s[g.n - 1];
}

// a (1 - t) + b t: exactly a at t = 0 and exactly b at t = 1 (the keyframes
// themselves), unlike a + (b - a) t.
GradStop Lerp(const GradStop& a, const GradStop& b, float t) {
    const float u = 1.f - t;
    GradStop o;
    o.pos = a.pos * u + b.pos * t;
    o.r = a.r * u + b.r * t;
    o.g = a.g * u + b.g * t;
    o.b = a.b * u + b.b * t;
    o.a = a.a * u + b.a * t;
    return o;
}

// ---- little-endian field access (byte by byte: independent of host order)

void PutU16(uint8_t* p, unsigned v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}
void PutU32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}
void PutF32(uint8_t* p, float f) {
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    PutU32(p, bits);
}
unsigned GetU16(const uint8_t* p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
uint32_t GetU32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
float GetF32(const uint8_t* p) {
    const uint32_t bits = GetU32(p);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

// CRC-32 (IEEE 802.3, reflected, init / final xor 0xFFFFFFFF), bitwise: no
// table, so there is nothing to initialize (and nothing writable).
uint32_t Crc32Update(uint32_t state, const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        state ^= p[i];
        for (int b = 0; b < 8; ++b) state = (state & 1u) ? (state >> 1) ^ 0xEDB88320u : (state >> 1);
    }
    return state;
}

// ---- locale-independent number text

// Fixed six decimals, at most 16 chars; returns the length.
int FormatFixed6(float v, char* out) {
    double d = (double)v;
    if (!(d == d)) d = 0.0;
    if (d > 9999.0) d = 9999.0;
    if (d < -9999.0) d = -9999.0;
    int n = 0;
    if (d < 0.0) {
        out[n++] = '-';
        d = -d;
    }
    const long long scaled = (long long)(d * 1000000.0 + 0.5);
    const long long ip = scaled / 1000000, fp = scaled % 1000000;
    char tmp[16];
    int t = 0;
    long long q = ip;
    do {
        tmp[t++] = (char)('0' + (int)(q % 10));
        q /= 10;
    } while (q > 0 && t < 8);
    while (t > 0) out[n++] = tmp[--t];
    out[n++] = '.';
    long long div = 100000;
    for (int i = 0; i < 6; ++i) {
        out[n++] = (char)('0' + (int)((fp / div) % 10));
        div /= 10;
    }
    return n;
}

bool IsSep(char c) { return c == ' ' || c == '\t' || c == ',' || c == ';' || c == '\r' || c == '\n'; }

void SkipSep(const char*& p, const char* end) {
    while (p < end && IsSep(*p)) ++p;
}

// [sign] digits [. digits] | [sign] . digits  — no exponent, no inf / nan.
bool ParseFloat(const char*& p, const char* end, float* out) {
    const char* q = p;
    bool neg = false;
    if (q < end && (*q == '-' || *q == '+')) {
        neg = *q == '-';
        ++q;
    }
    double v = 0.0;
    int digits = 0;
    while (q < end && *q >= '0' && *q <= '9') {
        if (digits < 18) v = v * 10.0 + (double)(*q - '0');
        ++digits;
        ++q;
    }
    if (q < end && *q == '.') {
        ++q;
        double scale = 0.1;
        int frac = 0;
        while (q < end && *q >= '0' && *q <= '9') {
            if (frac < 18) {
                v += (double)(*q - '0') * scale;
                scale *= 0.1;
            }
            ++frac;
            ++q;
        }
        digits += frac;
    }
    if (digits == 0) return false;
    if (q < end && !IsSep(*q)) return false;  // trailing junk glued to the number
    *out = (float)(neg ? -v : v);
    p = q;
    return true;
}

struct Writer {
    char* buf;
    size_t cap;
    size_t len = 0;
    void Put(const char* s) {
        while (*s) PutChar(*s++);
    }
    void PutChar(char c) {
        if (cap > 0 && len + 1 < cap) buf[len] = c;
        if (len < cap) ++len;  // counts what was asked; capped below
    }
    void PutNum(float v) {
        char tmp[24];
        const int n = FormatFixed6(v, tmp);
        for (int i = 0; i < n; ++i) PutChar(tmp[i]);
    }
    void PutInt(int v) {
        char tmp[16];
        int t = 0;
        unsigned u = v < 0 ? 0u : (unsigned)v;
        do {
            tmp[t++] = (char)('0' + (int)(u % 10u));
            u /= 10u;
        } while (u > 0 && t < 10);
        while (t > 0) PutChar(tmp[--t]);
    }
};

}  // namespace

// ================================================================== model

GradStops GradDefault() {
    GradStops g;
    g.n = 2;
    g.s[0] = GradStop{0.f, 0.f, 0.f, 0.f, 1.f};
    g.s[1] = GradStop{1.f, 1.f, 1.f, 1.f, 1.f};
    FillTail(g);
    return g;
}

GradStops GradFromList(const float* flat, int n) {
    if (!flat || n < 1) return GradDefault();
    GradStops g;
    g.n = n > kMaxGradStops ? kMaxGradStops : n;
    for (int i = 0; i < g.n; ++i) {
        g.s[i] = GradStop{flat[5 * i], flat[5 * i + 1], flat[5 * i + 2], flat[5 * i + 3], flat[5 * i + 4]};
    }
    GradNormalize(g);
    return g;
}

void GradNormalize(GradStops& g) {
    if (g.n < 1) {
        g = GradDefault();
        return;
    }
    if (g.n > kMaxGradStops) g.n = kMaxGradStops;
    for (int i = 0; i < g.n; ++i) {
        GradStop& s = g.s[i];
        s.pos = Clamp01(s.pos);
        s.r = Clamp01(s.r);
        s.g = Clamp01(s.g);
        s.b = Clamp01(s.b);
        s.a = Clamp01(s.a);
    }
    for (int i = 1; i < g.n; ++i) {  // stable insertion sort by position
        const GradStop key = g.s[i];
        int j = i - 1;
        while (j >= 0 && g.s[j].pos > key.pos) {
            g.s[j + 1] = g.s[j];
            --j;
        }
        g.s[j + 1] = key;
    }
    FillTail(g);
}

bool GradEqual(const GradStops& a, const GradStops& b) { return GradCompare(a, b) == 0; }

int GradCompare(const GradStops& a, const GradStops& b) {
    if (a.n != b.n) return a.n < b.n ? -1 : 1;
    for (int i = 0; i < a.n && i < kMaxGradStops; ++i) {
        const float x[5] = {a.s[i].pos, a.s[i].r, a.s[i].g, a.s[i].b, a.s[i].a};
        const float y[5] = {b.s[i].pos, b.s[i].r, b.s[i].g, b.s[i].b, b.s[i].a};
        for (int k = 0; k < 5; ++k) {
            if (x[k] < y[k]) return -1;
            if (x[k] > y[k]) return 1;
        }
    }
    return 0;
}

int GradAddStop(GradStops& g, float pos) {
    if (g.n >= kMaxGradStops || g.n < 1) return -1;
    pos = Clamp01(pos);
    const F4 c = GradSample(g, pos, false);
    int at = 0;
    while (at < g.n && g.s[at].pos <= pos) ++at;  // after any equal positions
    for (int i = g.n; i > at; --i) g.s[i] = g.s[i - 1];
    g.s[at] = GradStop{pos, c.r, c.g, c.b, c.a};
    ++g.n;
    GradNormalize(g);
    return at;
}

bool GradRemoveStop(GradStops& g, int index) {
    if (g.n <= kMinGradStops || index < 0 || index >= g.n) return false;
    for (int i = index; i + 1 < g.n; ++i) g.s[i] = g.s[i + 1];
    --g.n;
    FillTail(g);
    return true;
}

int GradMoveStop(GradStops& g, int index, float pos) {
    if (index < 0 || index >= g.n) return -1;
    pos = Clamp01(pos);
    const GradStop moved = GradStop{pos, g.s[index].r, g.s[index].g, g.s[index].b, g.s[index].a};
    const bool right = pos >= g.s[index].pos;
    GradStop others[kMaxGradStops];
    int m = 0;
    for (int i = 0; i < g.n; ++i)
        if (i != index) others[m++] = g.s[i];
    int at = 0;  // moving right lands after equal positions, moving left before them
    while (at < m && (right ? others[at].pos <= pos : others[at].pos < pos)) ++at;
    int w = 0;
    for (int i = 0; i < m + 1; ++i) {
        if (i == at) {
            g.s[w++] = moved;
        } else {
            g.s[w++] = others[i < at ? i : i - 1];
        }
    }
    FillTail(g);
    return at;
}

void GradSetColor(GradStops& g, int index, float r, float gg, float b, float a) {
    if (index < 0 || index >= g.n) return;
    g.s[index].r = Clamp01(r);
    g.s[index].g = Clamp01(gg);
    g.s[index].b = Clamp01(b);
    g.s[index].a = Clamp01(a);
    FillTail(g);
}

void GradPremul(const GradStops& g, float t, bool smooth, float out[4]) {
    const int n = g.n < 1 ? 1 : (g.n > kMaxGradStops ? kMaxGradStops : g.n);
    float pr = g.s[0].r * g.s[0].a, pg = g.s[0].g * g.s[0].a, pb = g.s[0].b * g.s[0].a, pa = g.s[0].a;
    for (int k = 0; k + 1 < n; ++k) {
        const float t0 = g.s[k].pos, t1 = g.s[k + 1].pos;
        if (t >= t0) {
            float f = t1 - t0 > 1e-6f ? (t - t0) / (t1 - t0) : 1.f;
            f = f < 0.f ? 0.f : (f > 1.f ? 1.f : f);
            if (smooth) f = f * f * (3.f - 2.f * f);
            const float a1 = g.s[k].a, a2 = g.s[k + 1].a;
            const float r1 = g.s[k].r * a1, r2 = g.s[k + 1].r * a2;
            const float g1 = g.s[k].g * a1, g2 = g.s[k + 1].g * a2;
            const float b1 = g.s[k].b * a1, b2 = g.s[k + 1].b * a2;
            pr = r1 + (r2 - r1) * f;
            pg = g1 + (g2 - g1) * f;
            pb = b1 + (b2 - b1) * f;
            pa = a1 + (a2 - a1) * f;
        }
    }
    out[0] = pr;
    out[1] = pg;
    out[2] = pb;
    out[3] = pa;
}

F4 GradSample(const GradStops& g, float t, bool smooth) {
    float c[4];
    GradPremul(g, t, smooth, c);
    F4 o;
    o.a = c[3];
    if (c[3] > 1e-6f) {
        o.r = c[0] / c[3];
        o.g = c[1] / c[3];
        o.b = c[2] / c[3];
        return o;
    }
    // Fully transparent here: the premultiplied colour carries nothing, so take
    // the neighbouring stops' straight colours (a stop added in a clear area
    // should not come out black).
    const int n = g.n < 1 ? 1 : (g.n > kMaxGradStops ? kMaxGradStops : g.n);
    o.r = g.s[0].r;
    o.g = g.s[0].g;
    o.b = g.s[0].b;
    for (int k = 0; k + 1 < n; ++k) {
        const float t0 = g.s[k].pos, t1 = g.s[k + 1].pos;
        if (t >= t0) {
            float f = t1 - t0 > 1e-6f ? (t - t0) / (t1 - t0) : 1.f;
            f = f < 0.f ? 0.f : (f > 1.f ? 1.f : f);
            if (smooth) f = f * f * (3.f - 2.f * f);
            o.r = g.s[k].r + (g.s[k + 1].r - g.s[k].r) * f;
            o.g = g.s[k].g + (g.s[k + 1].g - g.s[k].g) * f;
            o.b = g.s[k].b + (g.s[k + 1].b - g.s[k].b) * f;
        }
    }
    return o;
}

GradStops GradInterp(const GradStops& ain, const GradStops& bin, double t) {
    GradStops A = ain, B = bin;
    GradNormalize(A);
    GradNormalize(B);
    const float tt = (t >= 0.0 && t <= 1.0) ? (float)t : (t > 1.0 ? 1.f : 0.f);  // NaN -> 0
    GradStops out;
    if (A.n == B.n) {
        out.n = A.n;
        for (int i = 0; i < A.n; ++i) out.s[i] = Lerp(A.s[i], B.s[i], tt);
        GradNormalize(out);
        return out;
    }
    const bool a_longer = A.n > B.n;
    const GradStops& L = a_longer ? A : B;
    const GradStops& S = a_longer ? B : A;
    int claim[kMaxGradStops];
    for (int k = 0; k < kMaxGradStops; ++k) claim[k] = -1;
    int last = -1;
    for (int i = 0; i < S.n; ++i) {
        const int lo = last + 1, hi = L.n - S.n + i;  // leave room for the stops still to place
        int best = lo;
        float bd = std::fabs(L.s[lo].pos - S.s[i].pos);
        for (int j = lo + 1; j <= hi; ++j) {
            const float d = std::fabs(L.s[j].pos - S.s[i].pos);
            if (d < bd) {
                bd = d;
                best = j;
            }
        }
        claim[best] = i;
        last = best;
    }
    out.n = L.n;
    for (int k = 0; k < L.n; ++k) {
        GradStop partner;
        if (claim[k] >= 0) {
            partner = S.s[claim[k]];
        } else {
            const F4 c = GradSample(S, L.s[k].pos, false);
            partner = GradStop{L.s[k].pos, c.r, c.g, c.b, c.a};
        }
        out.s[k] = a_longer ? Lerp(L.s[k], partner, tt) : Lerp(partner, L.s[k], tt);
    }
    GradNormalize(out);
    return out;
}

// ================================================================== flat codec

const char* GradDecodeStatusName(int status) {
    switch (status) {
        case kGradDecodeOk: return "ok";
        case kGradDecodeClamped: return "clamped";
        case kGradDecodeNull: return "no data";
        case kGradDecodeTruncated: return "truncated";
        case kGradDecodeBadMagic: return "bad magic";
        case kGradDecodeBadVersion: return "bad version";
        case kGradDecodeBadCount: return "bad count";
        case kGradDecodeBadChecksum: return "bad checksum";
        default: return "?";
    }
}

size_t GradFlatSize(const GradStops& g) {
    int n = g.n < 1 ? 1 : (g.n > kMaxGradStops ? kMaxGradStops : g.n);
    return (size_t)kGradFlatHeaderBytes + (size_t)n * (size_t)kGradFlatStrideBytes;
}

size_t GradFlatten(const GradStops& in, void* buf, size_t cap) {
    GradStops g = in;
    GradNormalize(g);
    const size_t need = GradFlatSize(g);
    if (!buf || cap < need) return 0;
    uint8_t* p = (uint8_t*)buf;
    p[0] = 'M';
    p[1] = 'G';
    p[2] = 'S';
    p[3] = 'T';
    PutU16(p + 4, kGradFlatVersion);
    PutU16(p + 6, (unsigned)kGradFlatHeaderBytes);
    PutU16(p + 8, (unsigned)g.n);
    PutU16(p + 10, (unsigned)kGradFlatStrideBytes);
    for (int i = 0; i < g.n; ++i) {
        uint8_t* q = p + kGradFlatHeaderBytes + (size_t)i * kGradFlatStrideBytes;
        PutF32(q, g.s[i].pos);
        PutF32(q + 4, g.s[i].r);
        PutF32(q + 8, g.s[i].g);
        PutF32(q + 12, g.s[i].b);
        PutF32(q + 16, g.s[i].a);
    }
    uint32_t crc = 0xFFFFFFFFu;
    crc = Crc32Update(crc, p, 12);
    crc = Crc32Update(crc, p + kGradFlatHeaderBytes, (size_t)g.n * kGradFlatStrideBytes);
    PutU32(p + 12, ~crc);
    return need;
}

int GradUnflatten(const void* data, size_t size, GradStops* out) {
    *out = GradDefault();
    if (!data || size == 0) return kGradDecodeNull;
    if (size < (size_t)kGradFlatHeaderBytes) return kGradDecodeTruncated;
    const uint8_t* p = (const uint8_t*)data;
    if (p[0] != 'M' || p[1] != 'G' || p[2] != 'S' || p[3] != 'T') return kGradDecodeBadMagic;
    const unsigned version = GetU16(p + 4), hdr = GetU16(p + 6), count = GetU16(p + 8),
                   stride = GetU16(p + 10);
    const uint32_t crc_stored = GetU32(p + 12);
    // Version 0 was never written. Version 1 is exactly 16 / 20; a newer
    // writer may widen the header or the stop record (read the fields we know
    // through ITS offsets) and may exceed 16 stops (we keep the first 16).
    if (version == 0) return kGradDecodeBadVersion;
    if (hdr < (unsigned)kGradFlatHeaderBytes || stride < (unsigned)kGradFlatStrideBytes) return kGradDecodeBadVersion;
    if (version == kGradFlatVersion &&
        (hdr != (unsigned)kGradFlatHeaderBytes || stride != (unsigned)kGradFlatStrideBytes)) {
        return kGradDecodeBadVersion;
    }
    if (count == 0) return kGradDecodeBadCount;
    if (version == kGradFlatVersion && count > (unsigned)kMaxGradStops) return kGradDecodeBadCount;
    const size_t records = (size_t)count * (size_t)stride;
    if ((size_t)hdr + records > size) return kGradDecodeTruncated;
    uint32_t crc = 0xFFFFFFFFu;
    crc = Crc32Update(crc, p, 12);
    crc = Crc32Update(crc, p + hdr, records);
    if (~crc != crc_stored) return kGradDecodeBadChecksum;
    GradStops g;
    g.n = count > (unsigned)kMaxGradStops ? kMaxGradStops : (int)count;
    for (int i = 0; i < g.n; ++i) {
        const uint8_t* q = p + hdr + (size_t)i * stride;
        g.s[i] = GradStop{GetF32(q), GetF32(q + 4), GetF32(q + 8), GetF32(q + 12), GetF32(q + 16)};
    }
    GradNormalize(g);
    *out = g;
    return count > (unsigned)kMaxGradStops ? kGradDecodeClamped : kGradDecodeOk;
}

// ================================================================== text codec

size_t GradPrint(const GradStops& in, bool abbreviated, char* buf, size_t cap) {
    if (!buf || cap == 0) return 0;
    GradStops g = in;
    GradNormalize(g);
    Writer w{buf, cap};
    if (abbreviated) {
        w.PutInt(g.n);
        w.Put(g.n == 1 ? " stop" : " stops");
    } else {
        w.Put("MRDGradientStops\t");
        w.PutInt(g.n);
        for (int i = 0; i < g.n; ++i) {
            w.PutChar('\t');
            w.PutNum(g.s[i].pos);
            w.PutChar('\t');
            w.PutNum(g.s[i].r);
            w.PutChar('\t');
            w.PutNum(g.s[i].g);
            w.PutChar('\t');
            w.PutNum(g.s[i].b);
            w.PutChar('\t');
            w.PutNum(g.s[i].a);
        }
    }
    const size_t len = w.len < cap - 1 ? w.len : cap - 1;
    buf[len] = '\0';
    return len;
}

bool GradScan(const char* text, size_t len, GradStops* out) {
    if (!text || !out) return false;
    const char* p = text;
    const char* end = text + len;
    SkipSep(p, end);
    const size_t tag_len = 16;  // strlen("MRDGradientStops")
    if ((size_t)(end - p) < tag_len || std::memcmp(p, "MRDGradientStops", tag_len) != 0) return false;
    p += tag_len;
    if (p < end && !IsSep(*p)) return false;
    SkipSep(p, end);
    int n = 0, digits = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        n = n * 10 + (*p - '0');
        if (++digits > 3) return false;
        ++p;
    }
    if (digits == 0 || n < 1 || n > kMaxGradStops) return false;
    GradStops g;
    g.n = n;
    for (int i = 0; i < n; ++i) {
        float v[5];
        for (int k = 0; k < 5; ++k) {
            SkipSep(p, end);
            if (!ParseFloat(p, end, &v[k])) return false;
        }
        g.s[i] = GradStop{v[0], v[1], v[2], v[3], v[4]};
    }
    SkipSep(p, end);
    if (p != end) return false;  // trailing junk
    GradNormalize(g);
    *out = g;
    return true;
}

}  // namespace mrd
