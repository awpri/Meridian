// mrd_core: the Stabilize analysis cache (the "Analyze" button; see mrd/stabilize.h, mrd/stabsolve.h,
// mrd/stabanalyze.h).
//
// What it is. One analysis measures pairs of frames of a range (several strides, mrd/stabanalyze.h), solves
// their absolute poses (mrd/stabsolve.h) and keeps ONE ABSOLUTE POSE PER FRAME, relative to the first analysed
// frame, plus a small signature of each frame's picture. A frame's path is then read back with two lookups per
// neighbour, T(f -> g) = A_g o A_f^-1, and goes through the live path's weights, Correction and Max Correction
// (StabPathFromMotions), so "Analyzed" differs from "Live" only in where the neighbour displacements come from.
// No pixels are stored, so a render needs nothing but the stored bytes and the current frame.
//
// What is stored per frame (24 bytes): the similarity A_i(p) = c + s (p - c) + e about the layer centre c,
// s = (1 + a) + i b (complex: a turn + scale, exactly v2's M) and e = (ex, ey), as four float32s in
// FULL-RESOLUTION pixels (an analysis is only made at full resolution, so a render at any other resolution
// scales it by its own factor), then the 8-byte picture signature (mrd/stabilize.h StabSigCompute): at render
// a frame whose picture no longer matches its signature is matched live instead of trusting the stored path.
//
// Where it lives: the bytes ARE the value of a hidden arbitrary-data parameter (aegl/analysis.h): AE owns
// storing, copying, undoing and saving it, and a render reads the very same bytes through the parameter
// checkout, so what the Effect Controls show and what renders cannot differ. An empty analysis is the 64-byte
// header alone; a 240-frame one is 5.8 KB.
//
// Serialized form (flat, no pointers, little-endian, version 1, 64-byte header + 24 bytes per frame; frames
// bounded by kStabCacheMaxFrames):
//    0 u32 magic "MSTA"   4 u16 version   6 u16 header bytes   8 u64 key
//   16 i32 first frame    20 u32 frame count   24 i32 time step   28 u32 time scale
//   32 i32 layer w        36 i32 layer h       40 u32 motion (1 / 2)   44 u32 weak frames
//   48 u32 record bytes (24)   52 u32 CRC-32 of the records   56 u32 0   60 u32 CRC-32 of bytes 0..59
// StabCacheOpen never reads outside the given bytes, never trusts a count or a size that does not match them,
// and rejects non-finite values; a damaged, truncated or newer-version blob simply reads as "no analysis" (the
// effect then renders Live).
//
// Validity. `key` hashes everything that changes what a measurement is (Search Range, Accuracy's grid,
// Subpixel, the layer's size, the time base); Smoothing, Window, Correction, Max Correction, Zoom and Edges are
// applied at render from the stored poses and never invalidate. Motion: a cache analysed with rotation & scale
// (2) also serves translation-only (1: the whole-grid match is identical); the reverse is stale.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "mrd/stabilize.h"

namespace mrd {

inline constexpr uint32_t kStabCacheMagic = 0x4154534Du;  // bytes 'M' 'S' 'T' 'A'
inline constexpr uint16_t kStabCacheVersion = 1;
inline constexpr size_t kStabCacheHeaderBytes = 64;
inline constexpr size_t kStabCacheRecordBytes = 24;
inline constexpr int kStabCacheMaxFrames = 16384;  // 393 KB of records

struct StabCacheFrame {
    float ex = 0.f, ey = 0.f;  // translation (full-res px)
    float a = 0.f, b = 0.f;    // s = (1 + a) + i b
    uint8_t sig[kStabSigBytes] = {};
};

struct StabCache {
    uint64_t key = 0;
    int32_t first_frame = 0;
    int32_t time_step = 0;
    uint32_t time_scale = 0;
    int32_t layer_w = 0, layer_h = 0;
    uint32_t motion = 1;  // 1 translation, 2 + rotation & scale
    uint32_t weak = 0;    // frames the solve could not pin down well (see StabAnalyzer)
    std::vector<StabCacheFrame> frames;
};

enum class StabCacheStatus : int {
    Ok = 0,        // a usable analysis
    Empty,         // a valid header with no frames (nothing analysed yet)
    TooShort,      // fewer bytes than a header
    BadMagic,      // not a Stabilize analysis
    BadVersion,    // version 0: not written by any release
    NewerVersion,  // written by a newer plug-in: left alone, not usable here
    BadHeader,     // header checksum / geometry / count mismatch
    BadSize,       // byte count does not match the header
    BadCrc,        // the records do not match their checksum
    BadValue       // a non-finite or absurd value
};

// Everything that makes two analyses interchangeable (Search Range in full-res px).
struct StabCacheKeyIn {
    int search_range = 16;
    int gx = 24, gy = 16;  // the Accuracy grid
    int subpixel = 1;
    int layer_w = 0, layer_h = 0;  // full-resolution layer size
    int time_step = 0;
    uint32_t time_scale = 0;
};
uint64_t StabCacheKey(const StabCacheKeyIn& k);

// A read-only view of serialized bytes (header parsed, records left in place).
struct StabCacheView {
    const uint8_t* rec = nullptr;
    uint64_t key = 0;
    int32_t first_frame = 0;
    uint32_t count = 0;
    int32_t time_step = 0;
    uint32_t time_scale = 0;
    int32_t layer_w = 0, layer_h = 0;
    uint32_t motion = 1, weak = 0, payload_crc = 0;

    bool Contains(int frame) const { return frame >= first_frame && (int64_t)frame - first_frame < (int64_t)count; }
    // Record of an absolute frame number; false outside the range or on a non-finite value.
    bool Get(int frame, StabCacheFrame* out) const;
};

// Opens serialized bytes. verify_payload: also checks every record (checksum + finite); the per-render path
// passes false (header only: O(1)) after the bytes were verified once (project load / the Analyze that made them);
// Get() still rejects a bad record it reads.
StabCacheStatus StabCacheOpen(const uint8_t* p, size_t n, bool verify_payload, StabCacheView* v);

// Does an Ok / Empty status leave the bytes worth keeping? (Newer versions are kept untouched; anything damaged
// is replaced by the empty analysis.)
inline bool StabCacheKeep(StabCacheStatus s) {
    return s == StabCacheStatus::Ok || s == StabCacheStatus::Empty || s == StabCacheStatus::NewerVersion;
}

// Is the (Ok) cache the analysis of these settings? `motion` is the effect's current mode.
bool StabCacheUsable(const StabCacheView& v, uint64_t key, int motion);

// Serialization.
size_t StabCacheBytes(size_t frames);
void StabCacheSerialize(const StabCache& c, std::vector<uint8_t>* out);
StabCacheStatus StabCacheParse(const uint8_t* p, size_t n, StabCache* out);  // full check, copies the records
void StabCacheEmpty(std::vector<uint8_t>* out);                              // a valid header, no frames

// T(f -> g) of two stored frames (render px = full-res px x ds): false when f's scale is degenerate.
bool StabCacheRelative(const StabCacheFrame& f, const StabCacheFrame& g, float ds, StabMotion* out);

// How a frame's analysed path is read back.
struct StabPathQuery {
    int frame = 0;               // the current frame (absolute number)
    const int* off = nullptr;    // neighbour offsets, off[0..a.n) (frames)
    float ds = 1.f;              // render px per full-res px
    int total_frames = 0;        // the layer's length now (0 = unknown): ends of the analysis short of it are interior
};

// Does the analysis serve this frame? It must lie inside the analysed range and, at an INTERIOR end of the range
// (an end that is not the layer's own: first_frame > 0, or the analysis stops short of total_frames when that is
// known), at least `reach` frames from it on the side the smoothing window reaches (reach_back / reach_fwd: the
// farthest earlier / later neighbour in use). A window that would run off an interior end is shorter than the live
// window of the frames beyond it, which would show as a step in the correction; those frames render live.
bool StabCacheServes(const StabCacheView& v, int frame, int reach_back, int reach_fwd, int total_frames);

// The path (mx, my, A, B) of query.frame over the neighbour offsets: T(frame -> frame + off[k]) through
// StabPathFromMotions with `a`'s n, w[] (triangle weights), cur_w, amount, max_corr (render px) and motion; a
// neighbour outside the analysed range gets weight 0 (live: no pixels there). `sig` receives the stored signature
// of the frame. Returns false when the frame is not served (StabCacheServes). A whole-layer analysis has no
// interior ends.
bool StabAnalyzedPath(const StabCacheView& v, const StabPathQuery& q, StabArgs a, float* mx, float* my, float* A, float* B,
                      uint8_t sig[kStabSigBytes]);

// The analysis' one-line status for the effect's status row. AE limits a param NAME to 31 characters: every
// text is at most 30 with the largest possible numbers (checked in mrdtest); `cap` includes the terminator.
// `st` is what StabCacheOpen said of the bytes (v is only read when it is Ok), `usable` = StabCacheUsable for the
// current settings, `analyzed` = Motion Source is Analyzed, `in_range` = the current frame is served by it.
void StabCacheStatusText(StabCacheStatus st, const StabCacheView& v, bool usable, bool analyzed, bool in_range, char* out,
                         size_t cap);

// The frames one Analyze covers: all `total` of the layer when they fit kStabCacheMaxFrames, else that many centred on
// `current`, clamped to the layer (frames outside are not analyzed and render Live). `total <= 0`: nothing.
inline void StabAnalysisRange(int total, int current, int* first, int* count) {
    const int n = total <= 0 ? 0 : (total < kStabCacheMaxFrames ? total : kStabCacheMaxFrames);
    int f = 0;
    if (total > n) {
        const int64_t c = (int64_t)current - n / 2, hi = (int64_t)total - n;
        f = (int)(c < 0 ? 0 : (c > hi ? hi : c));
    }
    *first = f;
    *count = n;
}

uint32_t StabCrc32(const uint8_t* p, size_t n);

}  // namespace mrd
