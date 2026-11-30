// mrd_core: multi-stop gradients — the stop-set data model, its flat / text
// codecs and keyframe interpolation (the INF-10 arbitrary-data param). No AE
// headers: the aegl layer wraps these in the PF_Arbitrary_* handlers, the render
// path receives a decoded GradStops through the Recipe, and mrdtest exercises
// all of it without a host. The render engine that consumes a set
// (mrd/gradstops_render.h) is separate: other effects can take the same param.
//
// ---------------------------------------------------------------------------
// Data model
//   A stop is a position along the gradient (0..1) and a straight (not
//   premultiplied) RGBA colour (each 0..1, the working-space values AE
//   delivers). A set holds 1..kMaxGradStops stops, kept SORTED by position
//   (stable: equal positions keep their order — a hard edge). The editor never
//   goes below kMinGradStops (2); decoded data may hold 1 (a flat colour).
//   Normalize is the one place that enforces all of this, on every value that
//   enters the system (new, unflatten, scan, interpolate, checkout).
//
// Flat (on-disk, in the project file) format, version 1 — every multi-byte
// field LITTLE-ENDIAN, written byte by byte (never a struct memcpy), floats
// are IEEE-754 binary32 bit patterns:
//    0  4  magic "MGST"
//    4  2  version            = 1 (older / unknown-newer: see GradUnflatten)
//    6  2  header bytes       = 16 (offset of the first stop record)
//    8  2  stop count         = 1..16
//   10  2  stop record bytes  = 20 (a later version may add fields per stop;
//                                   readers use this stride, not sizeof)
//   12  4  CRC-32 (IEEE) over bytes 0..11 followed by the stop records
//   16     per stop: f32 position, f32 r, f32 g, f32 b, f32 a
//   Size = 16 + 20 n (<= 336 bytes).
//   Decoding NEVER fails hard: a truncated / corrupt / foreign buffer yields
//   the default gradient plus a status code (so a damaged project still opens).
//
// Interpolation between two keyframed sets (GradInterp, t in 0..1):
//   * equal counts: stop i of A blends with stop i of B (position and RGBA);
//   * different counts: the result has max(nA, nB) stops. Each stop of the
//     shorter set claims the nearest stop (by position) of the longer one,
//     strictly in order; every unclaimed stop of the longer set is paired with
//     the shorter set's own colour AT that position (so a stop that appears
//     between keyframes fades in as a stop on the existing curve, not as a
//     jump). Pairs then blend; the result is re-normalized (sorted).
//   t = 0 / 1 reproduce the keyframes' gradients (exactly for equal counts).
//
// Gradient evaluation (GradPremul): t before the first stop gives stop 0, past
// the last gives the last; between stops k and k+1 the factor
// f = (t - p_k) / (p_k+1 - p_k) (1 for a zero-width segment, so equal
// positions are hard edges), optionally smoothed (3f^2 - 2f^3), blends the
// PREMULTIPLIED colours (rgb x a) and a — a fade to a transparent stop never
// drags a dark colour in. Composited over the layer by opacity:
//   ga = a x opacity, out = (c x ga + src x src.a x (1 - ga)) / out.a,
//   out.a = ga + src.a (1 - ga).
// The engine's GPU mirror (core/kernels/mrd_gradstops_device.h) repeats GradPremul
// statement for statement.
#pragma once
#include <cstddef>
#include <cstdint>

#include "mrd/image.h"  // F4

namespace mrd {

inline constexpr int kMaxGradStops = 16;
inline constexpr int kMinGradStops = 2;

struct GradStop {
    float pos;
    float r, g, b, a;
};

// The in-memory arbitrary-data value (the host handle holds exactly this).
// Plain data (no constructors, so the Recipe stays memset-able), fixed size, so
// edits never reallocate; entries past n repeat the last stop (defined
// contents: bit-stable compare / checkout). Build one with GradDefault /
// GradFromList, or set n and the stops and call GradNormalize.
struct GradStops {
    int32_t n;
    GradStop s[kMaxGradStops];
};
static_assert(sizeof(GradStop) == 20, "GradStop layout is part of the in-memory contract");

// ---------------------------------------------------------------- model

GradStops GradDefault();                                   // black -> white, opaque
// A set from a flat list of n x {pos, r, g, b, a} (the manifest's default).
GradStops GradFromList(const float* flat, int n);
// Enforce every invariant (count 1..16, finite values, 0..1 ranges, sorted,
// defined tail). n <= 0 gives the default set.
void GradNormalize(GradStops& g);
bool GradEqual(const GradStops& a, const GradStops& b);    // normalized sets, bitwise-value equal
int GradCompare(const GradStops& a, const GradStops& b);   // -1 / 0 / +1: n, then per stop pos r g b a

// Editor operations (the custom UI and the tests). Indices refer to the
// sorted set; each returns the stop's index AFTER re-sorting (or -1 on refusal).
int GradAddStop(GradStops& g, float pos);                  // colour = the gradient there; -1 when full
bool GradRemoveStop(GradStops& g, int index);              // false when it would go below kMinGradStops
int GradMoveStop(GradStops& g, int index, float pos);      // clamps to 0..1, keeps the colour
void GradSetColor(GradStops& g, int index, float r, float gg, float b, float a);

// Straight RGBA of the gradient at t (linear or smooth; for the editor / bar).
F4 GradSample(const GradStops& g, float t, bool smooth);
// Premultiplied evaluation (the engine's arithmetic): out = {r a, g a, b a, a}.
void GradPremul(const GradStops& g, float t, bool smooth, float out[4]);

GradStops GradInterp(const GradStops& a, const GradStops& b, double t);

// ---------------------------------------------------------------- flat codec

inline constexpr uint16_t kGradFlatVersion = 1;
inline constexpr int kGradFlatHeaderBytes = 16;
inline constexpr int kGradFlatStrideBytes = 20;
inline constexpr size_t kGradFlatMaxBytes = kGradFlatHeaderBytes + kMaxGradStops * kGradFlatStrideBytes;

enum GradDecodeStatus : int {
    kGradDecodeOk = 0,
    kGradDecodeClamped,      // a newer file with more than 16 stops: the first 16 kept
    kGradDecodeNull,         // no data (null / empty)
    kGradDecodeTruncated,    // shorter than its own header / records say
    kGradDecodeBadMagic,
    kGradDecodeBadVersion,   // version 0 (never written), or a header / stride too small to read
    kGradDecodeBadCount,
    kGradDecodeBadChecksum,
};
inline bool GradDecodeUsable(int status) { return status == kGradDecodeOk || status == kGradDecodeClamped; }
const char* GradDecodeStatusName(int status);

size_t GradFlatSize(const GradStops& g);
// Writes the flat form of a (normalized) set; returns the bytes written, 0 when cap is too small.
size_t GradFlatten(const GradStops& g, void* buf, size_t cap);
// Always leaves *out a valid normalized set (the default on failure); returns the status.
int GradUnflatten(const void* data, size_t size, GradStops* out);

// ---------------------------------------------------------------- text codec
// One line: "MRDGradientStops<TAB>n<TAB>pos r g b a ..." (tab separated, six
// decimals, locale-independent — no printf / strtod). Used by the host's
// "copy keyframe data" and for the value column.
inline constexpr size_t kGradPrintMaxBytes = 1024;
// Writes at most cap bytes including the terminating NUL; returns the length
// (without the NUL), 0 when cap is 0. abbreviated = "n stops" only.
size_t GradPrint(const GradStops& g, bool abbreviated, char* buf, size_t cap);
// Parses the full form (separators: space, tab, comma, semicolon). False on any
// malformed / short / over-long input (*out untouched).
bool GradScan(const char* text, size_t len, GradStops* out);

}  // namespace mrd
