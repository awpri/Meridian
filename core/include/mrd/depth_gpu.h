// mrd_core: the GPU dispatch plan of the depth estimation engine (mrd/depth.h),
// independent of the host API. aegl instantiates it over After Effects' GPU
// worlds (aegl/depth_effect.h), the Metal parity smoke over plain MTLBuffers
// (tests/smoke_depth_estimate.mm) — so the smoke exercises the very ordering,
// world sizes and value structs the plug-in runs.
//
// The plan, in one command stream (hazards between dispatches are the host's
// business: AE / Metal order a pass after the one that wrote its input):
//   MrdDepthDown x frames        frame world -> F_k (2 wc x hc: cell stats)
//   MrdDepthTemporal x frames    F_k, F_cur -> S (accumulating, slot order)
//   MrdDepthCue, MrdDepthSky     S -> cues (3 wc x hc), sky columns
//   per flow pair (cur, cur +- 1)
//     MrdDepthLumaRow / GainStat / GainApply (the neighbour's exposure matched to the centre's),
//     MrdFlowDown / Coarse / Refine, MrdDepthParSmooth / ParStats / ParCell
//   MrdDepthRows, MrdDepthGlobal rows of cue medians; horizon + calibration
//   MrdDepthFuse, MrdDepthGuideH / GuideAB, MrdDepthApply
//
// The NEURAL plan (DepthGpuChainNeural) replaces everything between stage 1 and stage 7: the per-frame cells come back to the
// host, a DepthBackend (the neural network, mrd/depth_net.h) turns them into the near-ness grid there, the grid goes back, and
//   MrdDepthDown x frames  ->  [host: read cells, stabilize, network, write near]  ->  MrdDepthGuideH / GuideAB, MrdDepthApply
// finish on the device. The grid is ~480 x 270 cells (4 MB a frame), so the round trip costs about a millisecond.
#pragma once

#include <cstddef>
#include <vector>

#include "mrd/depth.h"
#include "mrd_kernel_values.h"

namespace mrd {

// DepthGpuChain's own error: the window is unusable (n outside 1..kDepthMaxFrames, cur outside it, or no world for
// the current frame). Any other non-zero return is the host backend's.
inline constexpr int kDepthGpuErrWindow = 1;

template <class World>
struct DepthGpuDispatch {
    const char* kernel = nullptr;
    unsigned grid_w = 0, grid_h = 0;
    const World* worlds[4] = {nullptr, nullptr, nullptr, nullptr};
    int n_worlds = 0;
    const void* values = nullptr;
    size_t values_size = 0;
};

// The values every depth dispatch starts from (stage-specific fields are set per dispatch). `nbx` / `nby` = the flow blocks
// (0 for a plan without flow).
template <class B>
MrdDepthValues DepthGpuBaseValues(const B& be, const DepthArgs& a, const DepthGrid& g, int nbx, int nby,
                                  const typename B::World* dstw, const typename B::World* srcw, int off_x, int off_y) {
    MrdDepthValues base;
    base.p0 = base.p1 = base.p2 = base.p3 = 0;
    base.in16f = 0;
    base.wc = g.wc;
    base.hc = g.hc;
    base.cell = g.cell;
    base.lwI = g.lwI;
    base.lhI = g.lhI;
    base.fw = base.fh = 0;
    base.wx = base.wy = 0;
    base.nbx = nbx;
    base.nby = nby;
    base.isCur = base.first = base.last = 0;
    base.gr = a.gr;
    base.show = a.show;
    base.nearIsWhite = a.near_is_white;
    base.dstW = be.Width(dstw);
    base.dstH = be.Height(dstw);
    base.offX = off_x;
    base.offY = off_y;
    base.srcW = be.Width(srcw);
    base.srcH = be.Height(srcw);
    base.wt = 1.f;
    base.tsigma = a.tsigma;
    base.prior = a.prior;
    base.atmosphere = a.atmosphere;
    base.sharpness = a.sharpness;
    base.parallax = a.parallax;
    base.horizon = a.horizon;
    base.edge = a.edge;
    base.contrast = a.contrast;
    base.gamma = a.gamma;
    base.layerX0 = a.layer_x0;
    base.layerY0 = a.layer_y0;
    return base;
}

// A host backend B provides:
//   using World = ...;
//   int  Create(int w, int h, World** out);   // a w x h BGRA float world; 0 = ok
//   int  Dispose(World*);
//   int  Pitch(const World*) const;            // in float4 pixels
//   int  Width(const World*) const, Height(const World*) const;
//   int  Run(const DepthGpuDispatch<World>* d, int count);
//   void Probe(const char* name, const World*);  // after Run, before the scratch worlds go (no-op in AE)
//
// `a` is bound: a.n / a.cur / a.tw / a.wx0 / a.wy0 as DepthBind sets them (tw 0 = no pixels for that slot),
// `frame[k]` = the frame world of slot k (frame[a.cur] = srcw), dstw = the world that receives the map (its
// pixel (x, y) at layer (a.layer_x0 + x, a.layer_y0 + y) and at srcw's (x + off_x, y + off_y)).
// Returns the first error (worlds are always disposed).
template <class B>
int DepthGpuChain(B& be, const DepthArgs& a, const typename B::World* const* frame, const typename B::World* dstw,
                  const typename B::World* srcw, int off_x, int off_y) {
    using World = typename B::World;
    using Disp = DepthGpuDispatch<World>;
    if (a.n < 1 || a.n > kDepthMaxFrames || a.cur < 0 || a.cur >= a.n || !frame[a.cur]) return kDepthGpuErrWindow;
    const DepthGrid g = DepthGridFor(a.lw, a.lh);
    const int wc = g.wc, hc = g.hc;
    const int n = a.n;

    // Flow pairs: (cur, cur - 1) then (cur, cur + 1), as the CPU backend runs them.
    FlowArgs fa;
    fa.block = kDepthFlowBlock;
    fa.cr = a.flow_cr < 1 ? 1 : (a.flow_cr > kFlowMaxCoarse ? kFlowMaxCoarse : a.flow_cr);
    fa.lw = (float)wc;
    fa.lh = (float)hc;
    const int nbx = FlowBlocksX(fa), nby = FlowBlocksY(fa), cw = FlowCoarseW(fa), ch = FlowCoarseH(fa);
    int pair_slot[2] = {-1, -1};
    int npairs = 0;
    if (a.parallax > 0.f)
        for (int q = 0; q < 2; ++q) {
            const int k = a.cur + (q == 0 ? -1 : 1);
            if (k >= 0 && k < n && frame[k] && a.tw[k] > 0.f) pair_slot[npairs++] = k;
        }

    World* F[kDepthMaxFrames] = {};
    World *S = nullptr, *cue = nullptr, *sky = nullptr, *rows = nullptr, *glob = nullptr, *nearw = nullptr, *ab = nullptr;
    World *gsum = nullptr, *lumC = nullptr;
    World *lumK[2] = {}, *gain[2] = {}, *G[2] = {};
    World *c0[2] = {}, *c1[2] = {}, *vc[2] = {}, *vf[2] = {}, *vs[2] = {}, *st[2] = {};
    int err = 0;
    // The current frame always takes part (weight 1 when the caller left its weight at 0), like the CPU engine.
    for (int k = 0; !err && k < n; ++k)
        if (frame[k] && (k == a.cur || a.tw[k] > 0.f)) err = be.Create(2 * wc, hc, &F[k]);
    if (!err) err = be.Create(2 * wc, hc, &S);
    if (!err) err = be.Create(3 * wc, hc, &cue);
    if (!err) err = be.Create(wc, 1, &sky);
    if (!err) err = be.Create(3, hc, &rows);
    if (!err) err = be.Create(3 + wc, 1, &glob);
    if (!err) err = be.Create(wc, hc, &nearw);
    if (!err) err = be.Create(wc, hc, &ab);
    if (!err) err = be.Create(wc, hc, &gsum);
    if (!err && npairs > 0) err = be.Create(hc, 1, &lumC);
    for (int q = 0; !err && q < npairs; ++q) {
        err = be.Create(hc, 1, &lumK[q]);
        if (!err) err = be.Create(1, 1, &gain[q]);
        if (!err) err = be.Create(wc, hc, &G[q]);
        if (!err) err = be.Create(cw, ch, &c0[q]);
        if (!err) err = be.Create(cw, ch, &c1[q]);
        if (!err) err = be.Create(nbx, nby, &vc[q]);
        if (!err) err = be.Create(nbx, nby, &vf[q]);
        if (!err) err = be.Create(nbx, nby, &vs[q]);
        if (!err) err = be.Create(2, 1, &st[q]);
    }

    if (!err) {
        const MrdDepthValues base = DepthGpuBaseValues(be, a, g, nbx, nby, dstw, srcw, off_x, off_y);

        // At most: n downs + n temporals + cue + sky + the centre's luma rows + 2 x 9 pair kernels + rows + global +
        // fuse + guide (2) + apply.
        constexpr int kMaxD = 2 * kDepthMaxFrames + 2 + 1 + 18 + 6;
        Disp d[kMaxD];
        MrdDepthValues v[kMaxD];
        MrdFlowValues fv[2];
        int nd = 0;
        auto add = [&](const char* kernel, unsigned gw, unsigned gh, const World* w0, const World* w1, const World* w2,
                       const World* w3, int nw, const MrdDepthValues& val) {
            v[nd] = val;
            d[nd].kernel = kernel;
            d[nd].grid_w = gw;
            d[nd].grid_h = gh;
            d[nd].worlds[0] = w0;
            d[nd].worlds[1] = w1;
            d[nd].worlds[2] = w2;
            d[nd].worlds[3] = w3;
            d[nd].n_worlds = nw;
            d[nd].values = &v[nd];
            d[nd].values_size = sizeof(v[nd]);
            ++nd;
        };
        auto addFlow = [&](const char* kernel, unsigned gw, unsigned gh, const World* w0, const World* w1,
                           const World* w2, const World* w3, int nw, const MrdFlowValues& val) {
            d[nd].kernel = kernel;
            d[nd].grid_w = gw;
            d[nd].grid_h = gh;
            d[nd].worlds[0] = w0;
            d[nd].worlds[1] = w1;
            d[nd].worlds[2] = w2;
            d[nd].worlds[3] = w3;
            d[nd].n_worlds = nw;
            d[nd].values = &val;
            d[nd].values_size = sizeof(val);
            ++nd;
        };

        // Stage 1 per present frame, stage 2 accumulating into S in slot order.
        int last_slot = -1;
        for (int k = 0; k < n; ++k)
            if (F[k]) last_slot = k;
        for (int k = 0; k < n; ++k) {
            if (!F[k]) continue;
            MrdDepthValues x = base;
            x.p0 = be.Pitch(frame[k]);
            x.p1 = be.Pitch(F[k]);
            x.fw = be.Width(frame[k]);
            x.fh = be.Height(frame[k]);
            x.wx = (int)a.wx0[k];
            x.wy = (int)a.wy0[k];
            add("MrdDepthDown", (unsigned)wc, (unsigned)hc, frame[k], F[k], nullptr, nullptr, 2, x);
        }
        bool first = true;
        for (int k = 0; k < n; ++k) {
            if (!F[k]) continue;
            MrdDepthValues x = base;
            x.p0 = be.Pitch(F[k]);
            x.p1 = be.Pitch(F[a.cur]);
            x.p2 = be.Pitch(S);
            x.wt = k == a.cur && !(a.tw[k] > 0.f) ? 1.f : a.tw[k];
            x.isCur = k == a.cur ? 1 : 0;
            x.first = first ? 1 : 0;
            x.last = k == last_slot ? 1 : 0;
            first = false;
            add("MrdDepthTemporal", (unsigned)wc, (unsigned)hc, F[k], F[a.cur], S, nullptr, 3, x);
        }
        {
            MrdDepthValues x = base;
            x.p0 = be.Pitch(S);
            x.p1 = be.Pitch(cue);
            add("MrdDepthCue", (unsigned)wc, (unsigned)hc, S, cue, nullptr, nullptr, 2, x);
            x.p1 = be.Pitch(sky);
            add("MrdDepthSky", (unsigned)wc, 1u, S, sky, nullptr, nullptr, 2, x);
        }
        // Stage 4 per pair: the exposure match, then the motion field and its statistics.
        if (npairs > 0) {
            MrdDepthValues x = base;
            x.p0 = be.Pitch(F[a.cur]);
            x.p1 = be.Pitch(lumC);
            add("MrdDepthLumaRow", (unsigned)hc, 1u, F[a.cur], lumC, nullptr, nullptr, 2, x);
        }
        for (int q = 0; q < npairs; ++q) {
            const int k = pair_slot[q];
            {
                MrdDepthValues x = base;
                x.p0 = be.Pitch(F[k]);
                x.p1 = be.Pitch(lumK[q]);
                add("MrdDepthLumaRow", (unsigned)hc, 1u, F[k], lumK[q], nullptr, nullptr, 2, x);
                x.p0 = be.Pitch(lumC);
                x.p1 = be.Pitch(lumK[q]);
                x.p2 = be.Pitch(gain[q]);
                add("MrdDepthGainStat", 1u, 1u, lumC, lumK[q], gain[q], nullptr, 3, x);
                x.p0 = be.Pitch(F[k]);
                x.p1 = be.Pitch(gain[q]);
                x.p2 = be.Pitch(G[q]);
                add("MrdDepthGainApply", (unsigned)wc, (unsigned)hc, F[k], gain[q], G[q], nullptr, 3, x);
            }
            MrdFlowValues& f = fv[q];
            f.pitch0 = be.Pitch(F[a.cur]);
            f.pitch1 = be.Pitch(G[q]);
            f.pitchC = be.Pitch(c0[q]);
            f.pitchV = be.Pitch(vc[q]);
            f.pitchO = 0;
            f.in16f = 0;
            f.w0 = wc;
            f.h0 = hc;
            f.w1 = wc;
            f.h1 = hc;
            f.cw = cw;
            f.ch = ch;
            f.nbx = nbx;
            f.nby = nby;
            f.block = fa.block;
            f.cr = fa.cr;
            f.lwI = wc;
            f.lhI = hc;
            f.wx0 = f.wy0 = f.wx1 = f.wy1 = 0;
            f.dstW = 0;
            f.dstH = 0;
            f.layerX0 = 0.f;
            f.layerY0 = 0.f;
            addFlow("MrdFlowDown", (unsigned)cw, (unsigned)ch, F[a.cur], G[q], c0[q], c1[q], 4, f);
            addFlow("MrdFlowCoarse", (unsigned)nbx, (unsigned)nby, c0[q], c1[q], vc[q], nullptr, 3, f);
            addFlow("MrdFlowRefine", (unsigned)nbx, (unsigned)nby, F[a.cur], G[q], vc[q], vf[q], 4, f);
            MrdDepthValues x = base;
            x.p0 = be.Pitch(vf[q]);
            x.p1 = be.Pitch(vs[q]);
            add("MrdDepthParSmooth", (unsigned)nbx, (unsigned)nby, vf[q], vs[q], nullptr, nullptr, 2, x);
            x.p0 = be.Pitch(vf[q]);
            x.p1 = be.Pitch(st[q]);
            add("MrdDepthParStats", 1u, 1u, vf[q], st[q], nullptr, nullptr, 2, x);
            x.p0 = be.Pitch(vs[q]);
            x.p1 = be.Pitch(st[q]);
            x.p2 = be.Pitch(cue);
            add("MrdDepthParCell", (unsigned)wc, (unsigned)hc, vs[q], st[q], cue, nullptr, 3, x);
        }
        {
            MrdDepthValues x = base;
            x.p0 = be.Pitch(cue);
            x.p1 = be.Pitch(rows);
            add("MrdDepthRows", (unsigned)hc, 1u, cue, rows, nullptr, nullptr, 2, x);
            x.p0 = be.Pitch(sky);
            x.p1 = be.Pitch(rows);
            add("MrdDepthGlobal", 1u, 1u, sky, rows, glob, nullptr, 3, x);
            x.p0 = be.Pitch(cue);
            x.p1 = be.Pitch(rows);
            x.p2 = be.Pitch(glob);
            x.p3 = be.Pitch(nearw);
            add("MrdDepthFuse", (unsigned)wc, (unsigned)hc, cue, rows, glob, nearw, 4, x);
            x.p0 = be.Pitch(F[a.cur]);
            x.p1 = be.Pitch(nearw);
            x.p2 = be.Pitch(gsum);
            add("MrdDepthGuideH", (unsigned)wc, (unsigned)hc, F[a.cur], nearw, gsum, nullptr, 3, x);
            x.p0 = be.Pitch(gsum);
            x.p1 = be.Pitch(ab);
            add("MrdDepthGuideAB", (unsigned)wc, (unsigned)hc, gsum, ab, nullptr, nullptr, 2, x);
            x.p0 = be.Pitch(ab);
            x.p1 = be.Pitch(srcw);
            x.p2 = be.Pitch(dstw);
            add("MrdDepthApply", (unsigned)base.dstW, (unsigned)base.dstH, ab, srcw, dstw, nullptr, 3, x);
        }
        err = be.Run(d, nd);
        if (!err) {  // the parity smoke reads the intermediate worlds here (other hosts: no-op)
            be.Probe("S", S);
            be.Probe("cue", cue);
            be.Probe("sky", sky);
            be.Probe("rows", rows);
            be.Probe("glob", glob);
            be.Probe("near", nearw);
            be.Probe("ab", ab);
            for (int q = 0; q < npairs; ++q) {
                be.Probe(q == 0 ? "vf0" : "vf1", vf[q]);
                be.Probe(q == 0 ? "st0" : "st1", st[q]);
                be.Probe(q == 0 ? "gain0" : "gain1", gain[q]);
            }
        }
    }

    int e2 = 0;
    auto dispose = [&](World* w) {
        if (!w) return;
        const int de = be.Dispose(w);
        if (!e2) e2 = de;
    };
    for (int q = 1; q >= 0; --q) {
        dispose(st[q]);
        dispose(G[q]);
        dispose(gain[q]);
        dispose(lumK[q]);
        dispose(vs[q]);
        dispose(vf[q]);
        dispose(vc[q]);
        dispose(c1[q]);
        dispose(c0[q]);
    }
    dispose(lumC);
    dispose(gsum);
    dispose(ab);
    dispose(nearw);
    dispose(glob);
    dispose(rows);
    dispose(sky);
    dispose(cue);
    dispose(S);
    for (int k = n - 1; k >= 0; --k) dispose(F[k]);
    return err ? err : e2;
}

// The neural plan (see the header). In addition to what DepthGpuChain needs, B provides
//   int Read(const World*, float* out);      // the world's w x h float4 pixels, tightly packed (the host's row pitch removed)
//   int Write(World*, const float* in);      // the same, back to the device
// Read completes the device work queued before it (the Down passes). `est` is called on the host with the work the CPU
// engine would hand it (per-frame cells, stabilized cells); it must fill w.near (the neural backend does, or runs the
// classical estimator). *estimator receives DepthWork::estimator (0 / 1 / 2, see mrd/depth.h).
template <class B>
int DepthGpuChainNeural(B& be, const DepthArgs& args, const typename B::World* const* frame, const typename B::World* dstw,
                        const typename B::World* srcw, int off_x, int off_y, const DepthBackend& est,
                        int* estimator = nullptr) {
    using World = typename B::World;
    using Disp = DepthGpuDispatch<World>;
    if (args.n < 1 || args.n > kDepthMaxFrames || args.cur < 0 || args.cur >= args.n || !frame[args.cur])
        return kDepthGpuErrWindow;
    const DepthArgs a = DepthSanitizedWindow(args);
    const DepthGrid g = DepthGridFor(a.lw, a.lh);
    const int wc = g.wc, hc = g.hc, n = a.n;
    const size_t nc = (size_t)wc * (size_t)hc;

    World* F[kDepthMaxFrames] = {};
    World *nearw = nullptr, *ab = nullptr, *gsum = nullptr;
    int err = 0;
    for (int k = 0; !err && k < n; ++k)
        if (frame[k] && (k == a.cur || a.tw[k] > 0.f)) err = be.Create(2 * wc, hc, &F[k]);
    if (!err) err = be.Create(wc, hc, &nearw);
    if (!err) err = be.Create(wc, hc, &ab);
    if (!err) err = be.Create(wc, hc, &gsum);

    if (!err) {
        const MrdDepthValues base = DepthGpuBaseValues(be, a, g, 0, 0, dstw, srcw, off_x, off_y);
        constexpr int kMaxD = kDepthMaxFrames + 4;
        Disp d[kMaxD];
        MrdDepthValues v[kMaxD];
        int nd = 0;
        auto add = [&](const char* kernel, unsigned gw, unsigned gh, const World* w0, const World* w1, const World* w2,
                       int nw, const MrdDepthValues& val) {
            v[nd] = val;
            d[nd].kernel = kernel;
            d[nd].grid_w = gw;
            d[nd].grid_h = gh;
            d[nd].worlds[0] = w0;
            d[nd].worlds[1] = w1;
            d[nd].worlds[2] = w2;
            d[nd].worlds[3] = nullptr;
            d[nd].n_worlds = nw;
            d[nd].values = &v[nd];
            d[nd].values_size = sizeof(v[nd]);
            ++nd;
        };
        // Stage 1 per present frame (what DepthGpuChain runs first).
        for (int k = 0; k < n; ++k) {
            if (!F[k]) continue;
            MrdDepthValues x = base;
            x.p0 = be.Pitch(frame[k]);
            x.p1 = be.Pitch(F[k]);
            x.fw = be.Width(frame[k]);
            x.fh = be.Height(frame[k]);
            x.wx = (int)a.wx0[k];
            x.wy = (int)a.wy0[k];
            add("MrdDepthDown", (unsigned)wc, (unsigned)hc, frame[k], F[k], nullptr, 2, x);
        }
        err = be.Run(d, nd);

        // The host stage: the cells of every frame -> the work the CPU engine builds -> w.near.
        DepthWork w;
        if (!err) {
            w.grid = g;
            w.n = n;
            w.cur = a.cur;
            std::vector<float> px(2 * nc * 4);
            for (int k = 0; !err && k < n; ++k) {
                w.present[k] = F[k] != nullptr;
                if (!F[k]) continue;
                err = be.Read(F[k], px.data());
                if (err) break;
                w.A[k].assign(nc, PxF{});
                w.B[k].assign(nc, DepthStat{});
                for (int j = 0; j < hc; ++j)
                    for (int i = 0; i < wc; ++i) {
                        const float* pa = &px[4 * ((size_t)j * 2 * wc + i)];
                        const float* pb = &px[4 * ((size_t)j * 2 * wc + wc + i)];
                        PxF& c = w.A[k][(size_t)j * wc + i];
                        c.blue = pa[0];
                        c.green = pa[1];
                        c.red = pa[2];
                        c.alpha = pa[3];
                        DepthStat& s = w.B[k][(size_t)j * wc + i];
                        s.var = pb[0];
                        s.g1 = pb[1];
                        s.g2 = pb[2];
                        s.pad = 0.f;
                    }
            }
            if (!err) {
                DepthStabilize(a, w);
                est.EstimateWork(a, w);
                if (w.near.size() != nc) err = kDepthGpuErrWindow;
            }
            if (!err) {
                std::vector<float> nv(nc * 4, 0.f);
                for (size_t q = 0; q < nc; ++q) {
                    nv[4 * q] = w.near[q];
                    nv[4 * q + 3] = 1.f;
                }
                err = be.Write(nearw, nv.data());
            }
        }
        if (!err) {
            if (estimator) *estimator = w.estimator;
            // Stages 7 - 8: the same three passes DepthGpuChain ends with.
            nd = 0;
            MrdDepthValues x = base;
            x.p0 = be.Pitch(F[a.cur]);
            x.p1 = be.Pitch(nearw);
            x.p2 = be.Pitch(gsum);
            add("MrdDepthGuideH", (unsigned)wc, (unsigned)hc, F[a.cur], nearw, gsum, 3, x);
            x.p0 = be.Pitch(gsum);
            x.p1 = be.Pitch(ab);
            add("MrdDepthGuideAB", (unsigned)wc, (unsigned)hc, gsum, ab, nullptr, 2, x);
            x.p0 = be.Pitch(ab);
            x.p1 = be.Pitch(srcw);
            x.p2 = be.Pitch(dstw);
            add("MrdDepthApply", (unsigned)base.dstW, (unsigned)base.dstH, ab, srcw, dstw, 3, x);
            err = be.Run(d, nd);
            if (!err) {
                be.Probe("near", nearw);
                be.Probe("ab", ab);
            }
        }
    }

    int e2 = 0;
    auto dispose = [&](World* wd) {
        if (!wd) return;
        const int de = be.Dispose(wd);
        if (!e2) e2 = de;
    };
    dispose(gsum);
    dispose(ab);
    dispose(nearw);
    for (int k = n - 1; k >= 0; --k) dispose(F[k]);
    return err ? err : e2;
}

}  // namespace mrd
