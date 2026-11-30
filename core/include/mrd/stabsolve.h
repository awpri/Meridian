// mrd_core: the Stabilize analysis' path solve (Analyze button; mrd/stabcache.h, mrd/stabanalyze.h).
//
// The measurements. An analysis measures PAIRS of frames, not only neighbours: frame f against f + 1 ... f + 8 (the
// live render also matches the current frame against every frame of its window directly, so the far ones are
// measured directly there too). Each pair says where frame f's content sits in frame g
// (the live engine's StabMeasure: a translation d and a turn / scale about the layer centre), together with how
// well it can say it (StabInfo: an information matrix). Summing one-frame hops instead (the first prototype)
// adds their errors up, and holding a weak hop still turns the whole path into a drift; measuring across
// several strides and solving once does neither.
//
// The solve. Frame i's pose is the similarity  p -> c + s_i (p - c) + e_i  about the layer centre c (frame 0:
// the identity; s_i = 1 + a_i + i b_i as a complex number, e_i the translation), and a pair measures
//     s_fg = s_g / s_f      e_fg = e_g - s_fg e_f.
// With  e_i = s_i v_i  the translations become differences,  s_g (v_g - v_f) = e_fg, i.e. v_g - v_f = e_fg / s_g,
// and with log s_i the turns do too, so both are linear: weighted least squares over a banded system (a pair
// couples frames at most the largest stride apart), solved by Cholesky in O(frames x stride^2):
//   1. translations with the turns taken as 0, only to find the pairs that disagree with the rest;
//   2. (motion 2) the turns and scales: log s_g - log s_f = log s_fg, weighted by each pair's information;
//   3. the translations again with every measurement carried to the common frame (divided by s_g) and its
//      information turned with it.
// Each pass is iterated with Cauchy weights on the Mahalanobis residual of every pair (iteratively reweighted
// least squares), so a pair the others contradict (something moving in the shot, a repeated texture matched
// at the wrong period) counts little, smoothly: there is no threshold below which a measurement is dropped, and
// a frame no pair constrains (black, flat, a cut) simply takes the line between the frames that are (a weak
// prior of 1e-3 px^-2 between consecutive frames keeps the system solvable and does exactly that).
//
// Information. A pair's weight is its StabInfo information matrix after a systematic floor: a match is never
// better than its sampling, so J_eff = (J^-1 + sigma_floor^2 I)^-1 per eigenvalue (a clean match tops out at
// 1 / sigma_floor^2, a weak one is left as measured). Pairs with no texture have J = 0 and cost nothing.
#pragma once

#include <cstddef>
#include <vector>

namespace mrd {

// One measurement between frames f < g (indices into the analysis).
struct StabPair {
    int f = 0, g = 0;
    double dx = 0.0, dy = 0.0;      // where frame f's content sits in frame g, at the layer centre (px)
    double ta = 0.0, tb = 0.0;      // the similarity s_fg = 1 + ta + i tb
    double jxx = 0.0, jxy = 0.0, jyy = 0.0;  // information of (dx, dy), px^-2, floor already applied (StabInfoFloor)
    double wturn = 0.0;             // information of the turn / scale: only relative values matter
};

// The pose of one frame relative to frame 0 and how well it is pinned down.
struct StabPose {
    double ex = 0.0, ey = 0.0;      // translation (px)
    double a = 0.0, b = 0.0;        // s = 1 + a + i b
    double precision = 0.0;         // the information of the pairs touching this frame (px^-2, after robust reweighting)
};

struct StabSolveStats {
    double rms_px = 0.0;            // rms residual of the pairs (px; each pair's translation against the solved poses)
    int pairs = 0;
    int downweighted = 0;           // pairs the robust weights cut below 0.3
};

// Solves n >= 1 frames from the pairs (motion 1: translations; 2: also turns and scales). Pairs with f >= g or an
// index outside 0..n-1 are ignored. Frame 0 is the identity.
void StabSolvePath(int n, const StabPair* pairs, size_t np, int motion, std::vector<StabPose>* out,
                   StabSolveStats* stats = nullptr);

// The systematic floor: eigenvalue-wise J_eff = J / (1 + J sigma_floor^2) of a symmetric 2 x 2 information matrix.
void StabInfoFloor(double jxx, double jxy, double jyy, double sigma_floor, double* oxx, double* oxy, double* oyy);

// A banded symmetric positive-definite solver (exposed for tests): half-bandwidth hb, unknowns u. A is built with
// Add(i, j, v) for j >= i (v added to A[i][j]; the mirror is implied), then Solve overwrites rhs with the solution.
class StabBandSolver {
public:
    StabBandSolver(int unknowns, int half_bandwidth);
    void Add(int i, int j, double v);
    bool Solve(std::vector<double>* rhs);  // false when A is not positive definite
private:
    int u_, hb_;
    std::vector<double> ab_;
};

}  // namespace mrd
