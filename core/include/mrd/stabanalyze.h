// mrd_core: the Stabilize analysis pass (the "Analyze" button; see mrd/stabcache.h, mrd/stabsolve.h).
//
// Frames are fed in time order as luma planes (StabQPlane: one byte per pixel, the only thing the matcher
// reads of a pixel) with their signatures. A ring of the last `max stride` planes is all that is kept: each new
// frame is measured against the frames 1 .. 8 before it (config.strides) with StabMeasure, the engine
// the live render uses, so a far neighbour is measured directly the way Live measures it instead of being
// reached through a chain of one-frame hops. Every measurement carries its information (StabInfo), the weights
// below make it a StabPair, and Finish() solves all the poses at once (StabSolvePath).
//
// Weights. J (StabInfo: the Lucas-Kanade normal matrix over the residual variance) is the information a match
// has IF it found the right peak; a gate scales it by how likely that is (StabInfo::z and basin: noise alone or
// a repeated texture has no peak worth the name: ~0; a flat or black frame has nothing to match: ~0), smoothly (no
// threshold at which a hop is "held"; a frame nothing pins down is carried by the line between the frames that
// are). Then the systematic floor: no match is better than sigma_floor (0.1 px; Subpixel off adds the integer
// quantization, 1/12 px^2 a side), and the solver rescales every pair's variance by the footage's own scatter.
//
// Weak frames. A frame is weak when the information of every pair touching it, after the robust weights, adds up
// to less than 4 px^-2: its pose is known to worse than +-0.5 px (1 sigma). The count is shown on the status line.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "mrd/stabcache.h"
#include "mrd/stabilize.h"
#include "mrd/stabsolve.h"

namespace mrd {

inline constexpr int kStabMaxStrides = 8;
inline constexpr double kStabWeakPrecision = 4.0;  // px^-2: below it a frame's pose is no better than +-0.5 px

// A serial-or-parallel `for`: calls job(i, ctx) for i in [0, count), in any order and from any threads, and
// returns when all are done. null = serial. (mrd_core owns no threads; the host glue may.)
using StabParallelFn = void (*)(int count, void (*job)(int index, void* ctx), void* ctx);

struct StabAnalyzerConfig {
    int lw = 0, lh = 0;        // plane size: the layer at full resolution
    int search_range = 16;     // px (the Search Range parameter)
    int gx = 24, gy = 16;      // the Accuracy grid
    int subpixel = 1;
    int motion = 1;            // 1 translation, 2 + rotation & scale
    // Every pair within the largest Smoothing window (8): what Live matches for one frame, measured once for both frames
    // of the pair. {1, 2, 4, 8} halves the work and gives up about 20 % of the path accuracy on noisy footage (measured).
    int strides[kStabMaxStrides] = {1, 2, 3, 4, 5, 6, 7, 8};
    int n_strides = 8;
    double sigma_floor = 0.1;  // px
    StabParallelFn parallel = nullptr;
};

struct StabAnalysisStats {
    int frames = 0;
    int pairs = 0;             // measurements made
    int downweighted = 0;      // pairs the robust weights cut below 0.3
    int weak = 0;              // frames pinned to worse than +-0.5 px
    double rms_px = 0.0;       // rms residual of the pairs against the solved poses
};

class StabAnalyzer {
public:
    explicit StabAnalyzer(const StabAnalyzerConfig& cfg);

    // The next frame, in time order. plane: lw x lh luma bytes (rowbytes apart), or null when the layer has no pixels
    // at this time; it is copied, the caller may release it at once. sig: the frame's signature (StabSigCompute).
    void Add(const uint8_t* plane, std::ptrdiff_t rowbytes, const uint8_t sig[kStabSigBytes]);
    int frames() const { return (int)sig_.size(); }

    // Solves every pose. `out` receives the poses, signatures and the weak count; its key / first frame / time
    // base / layer size are the caller's to fill (they describe the host's layer, not the pixels).
    void Finish(StabCache* out, StabAnalysisStats* stats);

private:
    StabAnalyzerConfig c_;
    int span_ = 1;                              // the largest stride: how many planes the ring keeps
    std::vector<std::vector<uint8_t>> ring_;    // plane i at ring_[i % (span_ + 1)]
    std::vector<char> present_;                 // per ring slot: holds a plane
    std::vector<std::vector<uint8_t>> sig_;     // signatures of all frames so far
    std::vector<StabPair> pairs_;
};

}  // namespace mrd
