// mrd_core: the neural depth backend of the depth engine (mrd/depth.h) — everything around a trained network that
// is NOT the network: how the working grid is shown to it, how its raw output is made stable from one frame to the
// next, and how that lands back on the grid, where stages 7 - 8 (the guided upsampling against the full-resolution
// picture, the export mapping) take over unchanged.
//
// The network itself is a `DepthNet`: an object that turns one 518 x 392 BGRA8 picture into a 518 x 392 float map of
// relative inverse depth (larger = nearer; scale and shift arbitrary, floating from picture to picture — a model that
// min-max normalizes each output, like Depth Anything V2 Small as converted by Apple, is exactly that). The Core ML
// implementation lives in aegl (aegl/src/depth_coreml.mm: Apple only, loads the model from a shared folder, one model
// per process, serialized predictions); the tests plug fakes through the same interface, so this file's maths — the
// layout, the resampling, the normalization, the temporal blend, the fallback — is tested without a model.
//
// What a prediction costs makes the design: one on the Apple Neural Engine is ~22 ms, and its output is a pure
// function of its input picture. So the backend predicts EACH FRAME OF THE WINDOW on that frame's own cells (not on the
// temporally averaged cells), and a frame that was rendered once need not be predicted again: a DepthNet may remember
// outputs by input content (the Core ML one does), which makes the steady-state cost one prediction per distinct
// frame, whichever order After Effects renders in, while the result never depends on what was rendered before.
//
// Per window frame k (cells A[k]):
//   Pack       the grid's cell colors (straight mean color over mid-gray where the cell is transparent) -> a 518 x 392
//              BGRA8 picture, the grid fitted inside it (aspect kept; the bars filled by repeating the edge cells, or by
//              mirroring the picture across its edge: kNetFitAuto mirrors the bars of a portrait picture and repeats those
//              of a landscape one, see NetAspect) or stretched over it (kNetStretch).
//   Predict    the network.
//   Unpack     its map sampled back at the grid's cell centers (bilinear).
//   Normalize  robust range: the lo_pct .. hi_pct percentiles of the frame's own values map to 0 .. 1 (clamped). The
//              network's per-picture scale and shift (what min-max normalization makes float between frames) cancel
//              exactly in this, and two outliers cannot set the range the way min and max do.
// Then, per cell, the normalized maps of the window frames are averaged with the temporal stage's weights (a triangle
// in time x the gate on the cell's own color difference to the centre frame: DepthTemporalGate), so a moving object
// keeps its own frame's depth and noise or flicker averages out. A frame the network failed on is left out; if the
// centre frame fails, or the network is not ready at all (model missing), the classical estimator runs instead and
// DepthWork::estimator says so.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "mrd/depth.h"

namespace mrd {

inline constexpr int kNetW = 518, kNetH = 392;  // the network's input and output size

class DepthNet {
public:
    virtual ~DepthNet() = default;
    virtual const char* Name() const = 0;
    // True when predictions can run (the model loads on the first call). False = missing or failed: Status() says why.
    virtual bool Ready() const = 0;
    virtual const char* Status() const = 0;
    // One prediction. bgra: kNetW x kNetH x 4 bytes (BGRA8, sRGB, tightly packed). out: kNetW x kNetH floats, larger =
    // nearer, any affine scale. False = the prediction failed (out is then undefined). Thread safe.
    virtual bool Predict(const std::uint8_t* bgra, float* out) const = 0;
};

enum NetAspect : int {
    kNetStretch = 0,  // the grid fills the whole network input (aspect distorted)
    kNetFit = 1,      // the grid fits inside it with its aspect kept; the bars repeat the edge cells
    kNetFitMirror = 2,  // the same layout, the bars filled by mirroring the picture across its edges (a natural continuation)
    // The same layout with the fill each kind of bar needs (measured on real footage, bench_depth_ai `real`): the bars to the
    // left and right of a portrait picture are MIRRORED (repeated edge cells make vertical streaks the network reads as a
    // near object: the depth rises along the picture's edge, a mean difference to the stretched map of 0.16 of the range in
    // the 4% left band of a 9:16 clip against 0.015 when mirrored); the bars above and below a landscape picture are REPEATED
    // (horizontal streaks look like ground or sky to it; mirroring them scored 0.01 - 0.04 lower non-sky on the synthetic scenes
    // and moved the left and bottom bands of real landscape clips 1.1 - 3.6x further from the stretched layout's).
    kNetFitAuto = 3,
};

struct NeuralOptions {
    int aspect = kNetFitAuto;
    // 1: one prediction per window frame, blended with the temporal stage's weights. 0: a single prediction of the
    // temporally stabilized frame (cheaper, cannot reuse a frame's prediction for its neighbours' windows).
    int per_frame = 1;
    float lo_pct = 0.01f, hi_pct = 0.99f;  // the robust range of each map: these percentiles -> 0 and 1
};

// Where the working grid sits in the network's input: net pixel = (o + cell * s) with the cell's center at +0.5.
struct NetLayout {
    float ox = 0.f, oy = 0.f;  // net px of the grid's top-left corner
    float sx = 1.f, sy = 1.f;  // net px per cell
    bool mirror_x = false;     // the bars left / right of the grid show it mirrored across its edges (else its edge cells repeated)
    bool mirror_y = false;     // the same for the bars above / below
};
NetLayout NetLayoutFor(int wc, int hc, int aspect);

// The grid's cells (straight color + alpha, DepthWork::A / SA) -> the network's BGRA8 input.
void NetPack(const PxF* cells, int wc, int hc, const NetLayout& lay, std::uint8_t* bgra);
// The network's map -> one value per cell (bilinear at the cell centers).
void NetUnpack(const float* d, int wc, int hc, const NetLayout& lay, float* out);

// The robust range of the values of the cells with include != 0 (all when null): the lo_pct and hi_pct quantiles,
// interpolated inside a 2048-bin histogram of their span (integer counts: the same on every machine).
struct NetRange {
    float lo = 0.f, hi = 1.f;
};
NetRange NetRangeOf(const float* v, const std::uint8_t* include, std::size_t n, float lo_pct, float hi_pct);
// (v - lo) / (hi - lo), clamped to 0..1; 0.5 for a degenerate range.
inline float NetNormalize(float v, const NetRange& r) {
    const float s = r.hi - r.lo;
    if (!(s > 1e-9f)) return 0.5f;
    const float t = (v - r.lo) / s;
    return t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
}

class NeuralDepthBackend final : public DepthBackend {
public:
    // `net` must outlive the backend (null = never ready: the classical estimator always runs).
    explicit NeuralDepthBackend(const DepthNet* net, const NeuralOptions& opt = NeuralOptions());
    const char* Name() const override { return "neural network"; }
    void EstimateWork(const DepthArgs& a, DepthWork& w) const override;
    const DepthNet* net() const { return net_; }

private:
    const DepthNet* net_;
    NeuralOptions opt_;
    std::unique_ptr<DepthBackend> classical_;
};

}  // namespace mrd
