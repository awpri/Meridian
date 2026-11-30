// Effect-side plumbing for "Depth Source": every effect that reads a depth layer can take its depth from the picture
// instead — Estimated (Classic), the depth engine's multi-cue estimator (mrd/depth.h), or Estimated (AI), the neural
// network behind it (mrd/depth_net.h, aegl/depth_coreml.h). One header so each effect's change stays small:
//
//   * the popup's values (kDepthSrc*) and the frame window of the estimate (the time hook, the pad);
//   * the estimate as a depth PLANE in the source's size and placement (far = white, the Z effects' Black Is Near), made on
//     the CPU or the GPU, and handed to the effect's own engine as its depth layer (CpuCtx / GpuCtx::src2): the engine
//     never learns where the depth came from, so Depth Is, Focus Depth ... mean the same thing for every source;
//   * the estimator choice: Classic = the engine's default; AI = the neural backend over the process-wide Core ML network,
//     which runs the classical estimator itself when the model is not there (a model that is missing never fails a render).
//
// Depth Source popup, 1-based, in this order in every manifest that has it (Z Comp has no Layer Brightness, see its own
// decode): Depth Layer (only the depth layer), Layer Brightness (the depth layer, else the layer's own brightness: what these
// effects did before Depth Source existed, and the default), Estimated (Classic), Estimated (AI).
#pragma once

#include <cstddef>
#include <cstring>
#include <vector>

#include "aegl/aegl.h"
#include "aegl/depth_coreml.h"
#include "aegl/depth_effect.h"
#include "mrd/depth_net.h"

namespace aegl {

inline constexpr int kDepthSrcLayer = 1, kDepthSrcBrightness = 2, kDepthSrcClassic = 3, kDepthSrcAI = 4;
// The estimate's window: this many frames either side of the current one (five frames).
inline constexpr int kDepthEstimateRadius = 2;

// A popup value -> a source; anything out of range reads as Layer Brightness (the old behavior).
inline int DepthSourceOf(double popup_value) {
    const int s = (int)popup_value;
    return s < kDepthSrcLayer || s > kDepthSrcAI ? kDepthSrcBrightness : s;
}
inline bool DepthSourceEstimated(int source) { return source >= kDepthSrcClassic; }

// The time hook of an effect with Depth Source: the frames either side only when the depth is estimated (every other
// source asks for exactly what the effect always did).
inline int DepthSourceFrames(int source, int radius, int* offsets, int max) {
    return DepthSourceEstimated(source) ? DepthFrameOffsets(radius, offsets, max) : 0;
}

// The pad of an effect with Depth Source: an estimate needs every frame whole (the grid, the row statistics and the guided
// filter never depend on the ROI), so the checkout grows to the layer, exactly like the warps with global maps.
inline void DepthSourcePad(const Recipe& rec, int source, int* pad_x, int* pad_y) {
    if (!DepthSourceEstimated(source)) return;
    int gx, gy;
    WarpGlobalPad(rec, &gx, &gy);
    if (gx > *pad_x) *pad_x = gx;
    if (gy > *pad_y) *pad_y = gy;
}

// The estimator a Depth Source asks for, for one render call (cheap to make: the network behind it is process-wide).
class DepthEstimator {
public:
    explicit DepthEstimator(int source) : ai_(source == kDepthSrcAI), nb_(&net_) {}
    // The backend for mrd::DepthRender (null = the classical estimator). The neural backend itself falls back to the
    // classical estimator when the network is not ready.
    const mrd::DepthBackend* Cpu() const { return ai_ ? &nb_ : nullptr; }
    // The backend for the GPU plan: only when the network is ready (the all-device classical chain otherwise).
    const mrd::DepthBackend* Gpu() const { return ai_ && net_.Ready() ? &nb_ : nullptr; }
    bool Ai() const { return ai_; }

private:
    bool ai_;
    SharedDepthNet net_;
    mrd::NeuralDepthBackend nb_;
};

// ---------------------------------------------------------------- the estimated plane

// Which checked-out layer is estimated and where its plane is handed over. The relief and glow engines read their depth
// layer as src2 (the defaults). MRD Z Comp has two depth layers (Depth A / Depth B = aux 0 / 1) and estimates two layers:
// its own input (kDepthOfInput) and the first layer param, Layer B, at the frame offsets (kDepthOfLayerB).
inline constexpr int kDepthOfInput = 0, kDepthOfLayerB = 1;
inline constexpr int kDepthToSrc2 = -1;  // else the aux layer slot 0 / 1

// The FrameSet of a layer param's frames at the offsets (layer slot j of a TimeOp's EffectDesc::time_layers), as the depth
// helpers read a FrameSet of the input.
inline FrameSet LayerFrameSet(const FrameSet* fs, int slot) {
    FrameSet f;
    if (!fs || slot < 0 || slot >= kTimeLayerSlots) return f;
    f.n = fs->n;
    for (int k = 0; k < fs->n && k < kMaxTimeFrames; ++k) {
        f.world[k] = fs->layer[slot][k];
        f.origin_x[k] = fs->layer_origin_x[slot][k];
        f.origin_y[k] = fs->layer_origin_y[slot][k];
        f.offset[k] = fs->offset[k];
    }
    return f;
}

// A CpuCtx whose depth layer is the estimate of the chosen layer's video, far = white, in the layer's own bit depth,
// at that layer's own placement; `fn(const CpuCtx&)` runs the effect's engine on it. A chosen layer that is not connected
// (Layer B) hands over nothing: fn runs on the ctx unchanged.
template <class P, class Fn>
PF_Err WithEstimatedDepthCpuAs(const CpuCtx& ctx, const Recipe& rec, int source, int of, int to, Fn&& fn) {
    PF_EffectWorld* in = of == kDepthOfLayerB ? ctx.src2 : ctx.src;
    if (!in) return fn(ctx);
    const int ox = of == kDepthOfLayerB ? ctx.origin2_x : ctx.origin_x;
    const int oy = of == kDepthOfLayerB ? ctx.origin2_y : ctx.origin_y;
    CpuCtx cin = ctx;
    cin.src = in;
    cin.origin_x = ox;
    cin.origin_y = oy;
    const FrameSet lf = LayerFrameSet(of == kDepthOfLayerB ? ctx.frames : nullptr, 0);
    if (of == kDepthOfLayerB) cin.frames = &lf;
    const mrd::ConstView<P> src = SrcView<P>(in);
    std::vector<P> plane((size_t)src.w * (size_t)src.h);
    const mrd::View<P> pv{plane.data(), src.w, src.h, (std::ptrdiff_t)((size_t)src.w * sizeof(P))};
    mrd::DepthArgs da = DepthEstimatedDefaults(rec, kDepthEstimateRadius);
    const float render_x0 = da.layer_x0, render_y0 = da.layer_y0;
    da.layer_x0 -= (float)ox;  // the plane's (0, 0) is the layer's
    da.layer_y0 -= (float)oy;
    da.origin_x = 0;
    da.origin_y = 0;
    const DepthEstimator est(source);
    const PF_Err err = DepthRunCpuInto<P>(cin, da, pv, render_x0, render_y0, est.Cpu());
    if (err) return err;
    PF_EffectWorld w;
    std::memset(&w, 0, sizeof(w));
    w.data = reinterpret_cast<PF_PixelPtr>(plane.data());
    w.rowbytes = (A_long)((size_t)src.w * sizeof(P));
    w.width = src.w;
    w.height = src.h;
    CpuCtx c2 = ctx;
    if (to == kDepthToSrc2) {
        c2.src2 = &w;
        c2.origin2_x = ox;
        c2.origin2_y = oy;
    } else {
        c2.aux[to] = &w;
        c2.aux_origin_x[to] = ox;
        c2.aux_origin_y[to] = oy;
    }
    return fn(static_cast<const CpuCtx&>(c2));
}

template <class Fn>
PF_Err WithEstimatedDepthCpu(const CpuCtx& ctx, const Recipe& rec, int source, Fn&& fn, int of = kDepthOfInput,
                             int to = kDepthToSrc2) {
    switch (ctx.format) {
        case PF_PixelFormat_ARGB32:
            return WithEstimatedDepthCpuAs<mrd::Px8>(ctx, rec, source, of, to, fn);
        case PF_PixelFormat_ARGB64:
            return WithEstimatedDepthCpuAs<mrd::Px16>(ctx, rec, source, of, to, fn);
        case PF_PixelFormat_ARGB128:
            return WithEstimatedDepthCpuAs<mrd::PxF>(ctx, rec, source, of, to, fn);
        default:
            return PF_Err_UNRECOGNIZED_PARAM_TYPE;
    }
}

// The same on the GPU: a BGRA128 world of the chosen layer's size and placement made by the depth engine's chain (the
// all-device classical one, or the neural plan with its host stage), handed to `fn(const GpuCtx&)`.
template <class Fn>
PF_Err WithEstimatedDepthGpu(const GpuCtx& ctx, const Recipe& rec, int source, Fn&& fn, int of = kDepthOfInput,
                             int to = kDepthToSrc2) {
    PF_EffectWorld* in = of == kDepthOfLayerB ? ctx.src2 : ctx.src;
    if (!in) return fn(ctx);
    const int ox = of == kDepthOfLayerB ? ctx.origin2_x : ctx.origin_x;
    const int oy = of == kDepthOfLayerB ? ctx.origin2_y : ctx.origin_y;
    GpuCtx cin = ctx;
    cin.src = in;
    cin.origin_x = ox;
    cin.origin_y = oy;
    const FrameSet lf = LayerFrameSet(of == kDepthOfLayerB ? ctx.frames : nullptr, 0);
    if (of == kDepthOfLayerB) cin.frames = &lf;
    PF_EffectWorld* plane = nullptr;
    PF_Err err = GpuCreateWorld(cin, in->width, in->height, &plane);
    if (!err) {
        mrd::DepthArgs da = DepthEstimatedDefaults(rec, kDepthEstimateRadius);
        const float render_x0 = da.layer_x0, render_y0 = da.layer_y0;
        da.layer_x0 -= (float)ox;
        da.layer_y0 -= (float)oy;
        const DepthEstimator est(source);
        err = RunDepthGpuInto(cin, da, plane, in, 0, 0, render_x0, render_y0, est.Gpu());
        if (!err) {
            GpuCtx c2 = ctx;
            if (to == kDepthToSrc2) {
                c2.src2 = plane;
                c2.origin2_x = ox;
                c2.origin2_y = oy;
            } else {
                c2.aux[to] = plane;
                c2.aux_origin_x[to] = ox;
                c2.aux_origin_y[to] = oy;
            }
            err = fn(static_cast<const GpuCtx&>(c2));
        }
    }
    if (plane) {
        const PF_Err de = GpuDisposeWorld(cin, plane);
        if (!err) err = de;
    }
    return err;
}

}  // namespace aegl
