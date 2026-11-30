// mrd_core: the zap-fan engine (Tier-8 T8-67 ZapFrom, T8-68 ZapTo) —
// lightning bolts to or from the edges of an object layer.
//
// Edge points (the analysis pass): the object's value V (alpha, or
// premultiplied luma) box-averaged over (2 blur + 1)^2 at the points of a
// layer-anchored gx x gy grid; the edge vector (dx, dy) = V(p + h) - V(p - h)
// per axis with h = blur + 1 (disjoint windows: a clean 0 -> 1 step reads 1);
// a point qualifies when |(dx, dy)| >= thr. Bolt k takes the qualifying point
// with the largest Hash01(k, point, salt) — a uniform random pick,
// deterministic — and the outward normal -(dx, dy) / |.|. None qualifies: the
// bolt is off.
// Bolts (ZapSeg, the Energy Zap primitive): mode 1 (to) runs from the source
// point to the edge point, both ends pinned; mode 2 (from) roots at the edge
// point and runs len x (0.5 + 0.5 hash) along the normal turned by up to
// +-spread, its free end wiggling. Glow + core as Energy Zap, light over the
// layer (or alone). show 2: the edge strength as gray (white where it
// qualifies).
// Layer-anchored on the whole object layer (hosts pad globally), so it never
// depends on the ROI. GPU mirror: core/kernels/mrd_zapfan_device.h
// (MrdZapFanPoints: one thread per bolt -> a 1-row world (x, y, nx, ny);
// MrdZapFan: the pixels).
#pragma once
#include <cstdint>

#include "mrd/image.h"

namespace mrd {

inline constexpr int kZapFanMax = 16;
inline constexpr int kZapFanMaxGrid = 64;
inline constexpr int kZapFanMaxBlur = 4;
inline constexpr float kZapFanOff = 1e29f;  // an off bolt's x (finite on purpose)

struct ZapFanArgs {
    int mode = 1;                 // 1 to, 2 from
    int n = 6;                    // bolts
    int use_luma = 0;             // edges from: 0 alpha, 1 premultiplied luma
    int blur = 2;                 // box radius (render px)
    float thr = 0.3f;             // edge strength threshold
    int gx = 48, gy = 36;         // candidate grid
    int lw = 1, lh = 1;           // layer size (render px)
    float px = 0.f, py = 0.f;     // source point (mode 1; layer render px)
    float len = 60.f;             // bolt length (mode 2; render px)
    float spread = 0.5f;          // mode 2: max turn off the normal (radians)
    float amp = 20.f, cell = 30.f, tau = 0.f, gain = 0.5f;  // bolt shape (Energy Zap)
    int oct = 4;
    float wc = 1.5f, wg = 8.f;    // core / glow widths (render px)
    float ci = 1.f, gi = 1.f;     // core / glow intensities
    float col[3] = {0.4f, 0.6f, 1.f};
    int only = 0, show = 1;
    uint32_t salt = 0;
    float layer_x0 = 0.f, layer_y0 = 0.f;  // layer coords of dst(0,0)
    int origin_x = 0, origin_y = 0;        // this layer's coord of dst(0,0)
    int origin2_x = 0, origin2_y = 0;      // the object layer's coord of dst(0,0)
};

inline int ZapFanGridPos(int i, int g, int len) { return ((2 * i + 1) * len) / (2 * g); }

// The object's value V at layer point (lx, ly), box-averaged; the view's
// (0,0) sits at layer (ox0, oy0). Taps outside read 0.
template <class P>
float ZapFanValue(const ConstView<P>& obj, const ZapFanArgs& a, int ox0, int oy0, int lx, int ly);

// Edge vector (dx, dy) at layer point (lx, ly).
template <class P>
void ZapFanEdge(const ConstView<P>& obj, const ZapFanArgs& a, int ox0, int oy0, int lx, int ly, float* dx,
                float* dy);

// Bolt k's edge point and outward normal; x = kZapFanOff when off.
template <class P>
void ZapFanPoint(const ConstView<P>& obj, const ZapFanArgs& a, int ox0, int oy0, int k, float* x, float* y,
                 float* nx, float* ny);

// obj may be empty (w == 0): every bolt is off (show 2 reads 0).
template <class P>
void ZapFanRender(const ConstView<P>& src, const ConstView<P>& obj, const View<P>& dst, const ZapFanArgs& args);

}  // namespace mrd
