// mrd_core: Stabilize analysis cache (see mrd/stabcache.h).
#include "mrd/stabcache.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace mrd {
namespace {

constexpr std::array<uint32_t, 256> MakeCrcTable() {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        t[i] = c;
    }
    return t;
}
constexpr std::array<uint32_t, 256> kCrcTable = MakeCrcTable();

// Little-endian accessors (the project file may travel between platforms).
inline uint32_t Rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
inline uint64_t Rd64(const uint8_t* p) { return (uint64_t)Rd32(p) | ((uint64_t)Rd32(p + 4) << 32); }
inline uint16_t Rd16(const uint8_t* p) { return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8)); }
inline void Wr32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
inline void Wr64(uint8_t* p, uint64_t v) {
    Wr32(p, (uint32_t)v);
    Wr32(p + 4, (uint32_t)(v >> 32));
}
inline void Wr16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
inline float RdF(const uint8_t* p) {
    const uint32_t u = Rd32(p);
    float f;
    std::memcpy(&f, &u, sizeof f);
    return f;
}
inline void WrF(uint8_t* p, float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof u);
    Wr32(p, u);
}

constexpr float kMaxShift = 1e7f;  // px: far past any real shot
constexpr float kMaxTurn = 1e3f;

inline bool RecordOk(const StabCacheFrame& f) {
    return std::isfinite(f.ex) && std::isfinite(f.ey) && std::isfinite(f.a) && std::isfinite(f.b) &&
           std::fabs(f.ex) <= kMaxShift && std::fabs(f.ey) <= kMaxShift && std::fabs(f.a) <= kMaxTurn &&
           std::fabs(f.b) <= kMaxTurn;
}

inline StabCacheFrame ReadRecord(const uint8_t* p) {
    StabCacheFrame f;
    f.ex = RdF(p);
    f.ey = RdF(p + 4);
    f.a = RdF(p + 8);
    f.b = RdF(p + 12);
    std::memcpy(f.sig, p + 16, kStabSigBytes);
    return f;
}

struct Fnv {
    uint64_t h = 1469598103934665603ull;
    void Byte(uint8_t b) { h = (h ^ b) * 1099511628211ull; }
    void U32(uint32_t v) {
        for (int i = 0; i < 4; ++i) Byte((uint8_t)(v >> (8 * i)));
    }
};

}  // namespace

uint32_t StabCrc32(const uint8_t* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = kCrcTable[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

uint64_t StabCacheKey(const StabCacheKeyIn& k) {
    Fnv f;
    f.U32(0x32414B53u);  // "SKA2": the key's own version (bump when the measurement changes)
    f.U32((uint32_t)k.search_range);
    f.U32((uint32_t)k.gx);
    f.U32((uint32_t)k.gy);
    f.U32((uint32_t)(k.subpixel != 0 ? 1 : 0));
    f.U32((uint32_t)k.layer_w);
    f.U32((uint32_t)k.layer_h);
    f.U32((uint32_t)k.time_step);
    f.U32(k.time_scale);
    return f.h;
}

bool StabCacheView::Get(int frame, StabCacheFrame* out) const {
    if (!rec || !Contains(frame)) return false;
    const StabCacheFrame f = ReadRecord(rec + (size_t)((int64_t)frame - first_frame) * kStabCacheRecordBytes);
    if (!RecordOk(f)) return false;
    *out = f;
    return true;
}

StabCacheStatus StabCacheOpen(const uint8_t* p, size_t n, bool verify_payload, StabCacheView* v) {
    if (!p || n < kStabCacheHeaderBytes) return StabCacheStatus::TooShort;
    if (Rd32(p) != kStabCacheMagic) return StabCacheStatus::BadMagic;
    const uint16_t ver = Rd16(p + 4);
    if (ver == 0) return StabCacheStatus::BadVersion;
    if (ver > kStabCacheVersion) return StabCacheStatus::NewerVersion;
    if (Rd16(p + 6) != kStabCacheHeaderBytes) return StabCacheStatus::BadHeader;
    if (StabCrc32(p, 60) != Rd32(p + 60)) return StabCacheStatus::BadHeader;
    StabCacheView t;
    t.key = Rd64(p + 8);
    t.first_frame = (int32_t)Rd32(p + 16);
    t.count = Rd32(p + 20);
    t.time_step = (int32_t)Rd32(p + 24);
    t.time_scale = Rd32(p + 28);
    t.layer_w = (int32_t)Rd32(p + 32);
    t.layer_h = (int32_t)Rd32(p + 36);
    t.motion = Rd32(p + 40);
    t.weak = Rd32(p + 44);
    t.payload_crc = Rd32(p + 52);
    if (Rd32(p + 48) != kStabCacheRecordBytes || t.count > (uint32_t)kStabCacheMaxFrames || t.layer_w < 0 ||
        t.layer_h < 0 || t.time_step < 0 || (t.motion != 1 && t.motion != 2) || t.weak > t.count)
        return StabCacheStatus::BadHeader;
    if (n < kStabCacheHeaderBytes + (size_t)t.count * kStabCacheRecordBytes) return StabCacheStatus::BadSize;
    t.rec = p + kStabCacheHeaderBytes;
    if (verify_payload) {
        if (StabCrc32(t.rec, (size_t)t.count * kStabCacheRecordBytes) != t.payload_crc) return StabCacheStatus::BadCrc;
        for (uint32_t i = 0; i < t.count; ++i)
            if (!RecordOk(ReadRecord(t.rec + (size_t)i * kStabCacheRecordBytes))) return StabCacheStatus::BadValue;
    }
    if (v) *v = t;
    return t.count == 0 ? StabCacheStatus::Empty : StabCacheStatus::Ok;
}

bool StabCacheUsable(const StabCacheView& v, uint64_t key, int motion) {
    return v.count > 0 && v.key == key && (v.motion == 2 || motion != 2);
}

size_t StabCacheBytes(size_t frames) { return kStabCacheHeaderBytes + frames * kStabCacheRecordBytes; }

void StabCacheSerialize(const StabCache& c, std::vector<uint8_t>* out) {
    const size_t nf = c.frames.size() < (size_t)kStabCacheMaxFrames ? c.frames.size() : (size_t)kStabCacheMaxFrames;
    out->assign(StabCacheBytes(nf), 0);
    uint8_t* p = out->data();
    for (size_t i = 0; i < nf; ++i) {
        uint8_t* r = p + kStabCacheHeaderBytes + i * kStabCacheRecordBytes;
        const StabCacheFrame& f = c.frames[i];
        WrF(r, f.ex);
        WrF(r + 4, f.ey);
        WrF(r + 8, f.a);
        WrF(r + 12, f.b);
        std::memcpy(r + 16, f.sig, kStabSigBytes);
    }
    Wr32(p, kStabCacheMagic);
    Wr16(p + 4, kStabCacheVersion);
    Wr16(p + 6, (uint16_t)kStabCacheHeaderBytes);
    Wr64(p + 8, c.key);
    Wr32(p + 16, (uint32_t)c.first_frame);
    Wr32(p + 20, (uint32_t)nf);
    Wr32(p + 24, (uint32_t)c.time_step);
    Wr32(p + 28, c.time_scale);
    Wr32(p + 32, (uint32_t)c.layer_w);
    Wr32(p + 36, (uint32_t)c.layer_h);
    Wr32(p + 40, c.motion == 2 ? 2u : 1u);
    Wr32(p + 44, c.weak < (uint32_t)nf ? c.weak : (uint32_t)nf);
    Wr32(p + 48, (uint32_t)kStabCacheRecordBytes);
    Wr32(p + 52, StabCrc32(p + kStabCacheHeaderBytes, nf * kStabCacheRecordBytes));
    Wr32(p + 60, StabCrc32(p, 60));
}

void StabCacheEmpty(std::vector<uint8_t>* out) {
    StabCache c;
    StabCacheSerialize(c, out);
}

StabCacheStatus StabCacheParse(const uint8_t* p, size_t n, StabCache* out) {
    StabCacheView v;
    const StabCacheStatus s = StabCacheOpen(p, n, true, &v);
    if (s != StabCacheStatus::Ok && s != StabCacheStatus::Empty) return s;
    StabCache c;
    c.key = v.key;
    c.first_frame = v.first_frame;
    c.time_step = v.time_step;
    c.time_scale = v.time_scale;
    c.layer_w = v.layer_w;
    c.layer_h = v.layer_h;
    c.motion = v.motion;
    c.weak = v.weak;
    c.frames.resize(v.count);
    for (uint32_t i = 0; i < v.count; ++i) c.frames[i] = ReadRecord(v.rec + (size_t)i * kStabCacheRecordBytes);
    if (out) *out = std::move(c);
    return s;
}

bool StabCacheRelative(const StabCacheFrame& f, const StabCacheFrame& g, float ds, StabMotion* out) {
    // T(f -> g): s = s_g / s_f, e = e_g - s e_f   (the similarity A_g o A_f^-1)
    const double fr = 1.0 + (double)f.a, fi = (double)f.b;
    const double gr = 1.0 + (double)g.a, gi = (double)g.b;
    const double den = fr * fr + fi * fi;
    if (!(den > 1e-6)) return false;
    const double sr = (gr * fr + gi * fi) / den, si = (gi * fr - gr * fi) / den;
    const double ex = (double)g.ex - (sr * (double)f.ex - si * (double)f.ey);
    const double ey = (double)g.ey - (sr * (double)f.ey + si * (double)f.ex);
    out->dx = (float)(ex * (double)ds);
    out->dy = (float)(ey * (double)ds);
    out->ta = (float)(sr - 1.0);
    out->tb = (float)si;
    return true;
}

bool StabCacheServes(const StabCacheView& v, int frame, int reach_back, int reach_fwd, int total_frames) {
    if (!v.Contains(frame)) return false;
    const int64_t first = v.first_frame, last = first + (int64_t)v.count - 1;
    if (first > 0 && (int64_t)frame - first < (int64_t)(reach_back > 0 ? reach_back : 0)) return false;
    if (total_frames > 0 && last + 1 < (int64_t)total_frames && last - (int64_t)frame < (int64_t)(reach_fwd > 0 ? reach_fwd : 0))
        return false;
    return true;
}

bool StabAnalyzedPath(const StabCacheView& v, const StabPathQuery& q, StabArgs a, float* mx, float* my, float* A, float* B,
                      uint8_t sig[kStabSigBytes]) {
    const int n = a.n < 0 ? 0 : (a.n < kTimeMaxFrames ? a.n : kTimeMaxFrames);
    a.n = n;
    int back = 0, fwd = 0;
    for (int k = 0; k < n; ++k) {
        if (a.w[k] == 0.f) continue;
        if (q.off[k] < 0) back = back > -q.off[k] ? back : -q.off[k];
        if (q.off[k] > 0) fwd = fwd > q.off[k] ? fwd : q.off[k];
    }
    if (!StabCacheServes(v, q.frame, back, fwd, q.total_frames)) return false;
    StabCacheFrame f;
    if (!v.Get(q.frame, &f)) return false;
    std::memcpy(sig, f.sig, kStabSigBytes);
    StabMotion mo[kTimeMaxFrames];
    for (int k = 0; k < n; ++k) {
        if (a.w[k] == 0.f) continue;
        StabCacheFrame g;
        const int64_t gf = (int64_t)q.frame + q.off[k];
        if (gf < INT32_MIN || gf > INT32_MAX || !v.Get((int)gf, &g) || !StabCacheRelative(f, g, q.ds, &mo[k])) a.w[k] = 0.f;
    }
    StabPathFromMotions(mo, a, mx, my, A, B);
    return true;
}

void StabCacheStatusText(StabCacheStatus st, const StabCacheView& v, bool usable, bool analyzed, bool in_range, char* out,
                         size_t cap) {
    if (!out || cap == 0) return;
    if (st == StabCacheStatus::NewerVersion) {
        std::snprintf(out, cap, "Newer analysis: redo it");
    } else if (st != StabCacheStatus::Ok) {
        std::snprintf(out, cap, analyzed ? "No analysis: using Live" : "No analysis (Live)");
    } else if (!usable) {
        std::snprintf(out, cap, analyzed ? "Out of date: using Live" : "Out of date (Live)");
    } else if (!analyzed) {
        std::snprintf(out, cap, "Analysis ready: %u frames", (unsigned)v.count);
    } else if (!in_range) {
        std::snprintf(out, cap, "Frame not analyzed: Live");
    } else if (v.weak > 0) {
        std::snprintf(out, cap, "Analyzed: %u fr, weak %u", (unsigned)v.count, (unsigned)v.weak);
    } else {
        std::snprintf(out, cap, "Analyzed: %u frames", (unsigned)v.count);
    }
}

}  // namespace mrd
