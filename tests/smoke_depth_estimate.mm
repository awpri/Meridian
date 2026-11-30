// Depth Estimate parity smoke (INF-06): the depth engine's whole GPU chain — the
// SAME dispatch plan the plug-in runs (mrd/depth_gpu.h) over plain MTLBuffers,
// the embedded Metal source compiled as After Effects compiles it — against the
// CPU engine (mrd::DepthAnalyze / DepthSynthesize), on the synthetic ground-truth
// scenes (tests/depth_scenes.h). Reports, per stage, how far the device is from
// the CPU, then the exported map; also times both at 1920 x 1080 when
// MRD_DEPTH_BENCH=1 (CPU / Metal ms per frame).
//
// Determinism contract (mrd/depth.h): the working grid, the flow vectors, the
// histograms and the percentiles are exact; the float stages agree to ulps.
// What this test pins: stage-by-stage maxima and the exported map's pixel
// agreement (thresholds below, with the measured values in CHANGELOG.md).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifdef MRD_BUILD_MODELS_DIR
#include "aegl/depth_coreml.h"
#endif
#include "depth_scenes.h"
#include "kernels_metal.h"
#include "mrd/depth.h"
#include "mrd/depth_gpu.h"
#include "mrd/depth_net.h"
#include "mrd_kernel_values.h"

namespace {

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

const char* const kKernels[] = {"MrdDepthDown",     "MrdDepthTemporal", "MrdDepthCue",      "MrdDepthSky",
                                "MrdDepthLumaRow",  "MrdDepthGainStat", "MrdDepthGainApply", "MrdFlowDown",
                                "MrdFlowCoarse",    "MrdFlowRefine",    "MrdDepthParSmooth", "MrdDepthParStats",
                                "MrdDepthParCell",  "MrdDepthRows",     "MrdDepthGlobal",   "MrdDepthFuse",
                                "MrdDepthGuideH",   "MrdDepthGuideAB",  "MrdDepthApply"};

struct MWorld {
    id<MTLBuffer> buf = nil;
    int w = 0, h = 0;
};

struct Metal {
    using World = MWorld;
    id<MTLDevice> dev = nil;
    id<MTLCommandQueue> queue = nil;
    std::map<std::string, id<MTLComputePipelineState>> pso;
    std::map<std::string, std::vector<float>> probed;  // stage name -> float4 pixels
    std::map<std::string, std::pair<int, int>> probed_dims;
    double last_gpu_ms = 0.0;

    int Create(int w, int h, World** out) {
        MWorld* m = new MWorld;
        m->w = w;
        m->h = h;
        m->buf = [dev newBufferWithLength:(NSUInteger)w * h * 16 options:MTLResourceStorageModeShared];
        std::memset([m->buf contents], 0, (size_t)w * h * 16);
        *out = m;
        return m->buf ? 0 : 1;
    }
    int Dispose(World* m) {
        [m->buf release];
        delete m;
        return 0;
    }
    int Pitch(const World* m) const { return m->w; }
    int Width(const World* m) const { return m->w; }
    int Height(const World* m) const { return m->h; }
    void Probe(const char* name, const World* m) {
        probed[name].assign((const float*)[m->buf contents], (const float*)[m->buf contents] + (size_t)m->w * m->h * 4);
        probed_dims[name] = {m->w, m->h};
    }
    // The neural plan's host stage (mrd::DepthGpuChainNeural): shared-storage buffers, so a copy.
    int Read(const World* m, float* out) {
        std::memcpy(out, [m->buf contents], (size_t)m->w * m->h * 16);
        return 0;
    }
    int Write(World* m, const float* in) {
        std::memcpy([m->buf contents], in, (size_t)m->w * m->h * 16);
        return 0;
    }
    int Run(const mrd::DepthGpuDispatch<World>* d, int count) {
        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
        for (int i = 0; i < count; ++i) {
            auto it = pso.find(d[i].kernel);
            if (it == pso.end()) {
                std::printf("FAIL: no pipeline for %s\n", d[i].kernel);
                return 1;
            }
            [enc setComputePipelineState:it->second];
            for (int k = 0; k < d[i].n_worlds; ++k) [enc setBuffer:d[i].worlds[k]->buf offset:0 atIndex:(NSUInteger)k];
            [enc setBytes:d[i].values length:d[i].values_size atIndex:(NSUInteger)d[i].n_worlds];
            MTLSize tpg = MTLSizeMake([it->second threadExecutionWidth], 16, 1);
            [enc dispatchThreadgroups:MTLSizeMake(DivUp(d[i].grid_w, tpg.width), DivUp(d[i].grid_h, tpg.height), 1)
                threadsPerThreadgroup:tpg];
        }
        [enc endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        last_gpu_ms = ([cmd GPUEndTime] - [cmd GPUStartTime]) * 1000.0;
        return [cmd error] ? 1 : 0;
    }
};

// A stand-in for the network: a deterministic function of the input bytes (rows near the bottom are nearer, brighter is
// nearer, the picture's own gradient adds detail), so the neural plan's maths and its host stage are tested without a model
// (the real network's own CPU / GPU agreement is the Metal rig's and smoke_depth_coreml's job). Its scale and shift float with
// the picture's mean, like the real one's per-image normalization.
class FakeNet final : public mrd::DepthNet {
public:
    const char* Name() const override { return "fake net"; }
    bool Ready() const override { return true; }
    const char* Status() const override { return ""; }
    bool Predict(const std::uint8_t* bgra, float* out) const override {
        double mean = 0.0;
        for (int i = 0; i < mrd::kNetW * mrd::kNetH; ++i) mean += bgra[i * 4 + 1];
        mean /= (double)(mrd::kNetW * mrd::kNetH) * 255.0;
        for (int y = 0; y < mrd::kNetH; ++y)
            for (int x = 0; x < mrd::kNetW; ++x) {
                const std::uint8_t* p = bgra + ((size_t)y * mrd::kNetW + x) * 4;
                const float luma = (0.2126f * p[2] + 0.7152f * p[1] + 0.0722f * p[0]) / 255.f;
                out[(size_t)y * mrd::kNetW + x] = (float)((0.2 + mean) * (0.6f * (float)y / mrd::kNetH + 0.4f * luma) + 3.0 * mean);
            }
        return true;
    }
};

struct Case {
    const char* name;
    int W, H;
    int radius;       // window radius (frames each side)
    float cam_dx;     // camera translation per frame (m) for the parallax variants
    int show;
    int near_white;
    float sigma;      // sensor noise
    int win_x, win_y, win_w, win_h;  // the exported window (0 = the whole frame): dst(0, 0) = the layer's (win_x, win_y)
};

mrd::PxF ToArgb(const float* bgra) { return mrd::PxF{bgra[3], bgra[2], bgra[1], bgra[0]}; }

struct Diff {
    double max = 0.0, mean = 0.0, frac_over = 0.0;
};

Diff Compare(const std::vector<float>& a, const std::vector<float>& b, double over) {
    Diff d;
    size_t n = a.size(), cnt = 0;
    for (size_t i = 0; i < n; ++i) {
        const double e = std::fabs((double)a[i] - (double)b[i]);
        if (e > d.max) d.max = e;
        d.mean += e;
        if (e > over) ++cnt;
    }
    d.mean /= (double)(n ? n : 1);
    d.frac_over = (double)cnt / (double)(n ? n : 1);
    return d;
}

}  // namespace

int main() {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) {
            std::printf("SKIP: no Metal device available\n");
            return 0;
        }
        NSString* source = [NSString stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\n%s", kMrdMetalSource];
        NSError* err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:source options:nil error:&err];
        if (!lib) {
            std::printf("FAIL: Metal compile: %s\n", err ? [[err localizedDescription] UTF8String] : "(no info)");
            return 1;
        }
        Metal gpu;
        gpu.dev = dev;
        gpu.queue = [dev newCommandQueue];
        for (const char* k : kKernels) {
            NSError* perr = nil;
            id<MTLFunction> fn = [lib newFunctionWithName:[NSString stringWithUTF8String:k]];
            id<MTLComputePipelineState> p = fn ? [dev newComputePipelineStateWithFunction:fn error:&perr] : nil;
            if (!p) {
                std::printf("FAIL: kernel/pipeline missing: %s (%s)\n", k, perr ? [[perr localizedDescription] UTF8String] : "");
                return 1;
            }
            gpu.pso[k] = p;
        }
        std::printf("smoke MrdDepth chain: %zu kernels compiled on %s\n", gpu.pso.size(), [[dev name] UTF8String]);

        const bool bench = std::getenv("MRD_DEPTH_BENCH") != nullptr;
        std::vector<Case> cases = {
            {"static 480x270 (cell 1)", 480, 270, 0, 0.f, 0, 1, 0.01f, 0, 0, 0, 0},
            {"3 frames, parallax 480x270", 480, 270, 1, 0.12f, 0, 1, 0.01f, 0, 0, 0, 0},
            {"5 frames, parallax 960x540 (cell 2)", 960, 540, 2, 0.06f, 0, 1, 0.01f, 0, 0, 0, 0},
            {"odd 500x282, overlay (partial cells)", 500, 282, 1, 0.12f, 1, 0, 0.01f, 0, 0, 0, 0},
            {"tiny 37x23, 3 frames", 37, 23, 1, 0.5f, 0, 1, 0.01f, 0, 0, 0, 0},
            {"window 301x177 at (43, 29) of 3 frames 480x270", 480, 270, 1, 0.12f, 0, 0, 0.01f, 43, 29, 301, 177},
        };
        if (bench) {
            cases.push_back({"bench 1920x1080 1 frame (cell 4)", 1920, 1080, 0, 0.f, 0, 1, 0.01f, 0, 0, 0, 0});
            cases.push_back({"bench 1920x1080 3 frames (cell 4)", 1920, 1080, 1, 0.03f, 0, 1, 0.01f, 0, 0, 0, 0});
            cases.push_back({"bench 1920x1080 5 frames (cell 4)", 1920, 1080, 2, 0.03f, 0, 1, 0.01f, 0, 0, 0, 0});
        }

        int fails = 0;
        for (const Case& c : cases) {
            const bool is_bench = std::strncmp(c.name, "bench", 5) == 0;
            // Scenes: frame k = camera at k * cam_dx (static camera when 0), fresh noise per frame.
            depthscene::Spec sp = depthscene::DefaultSpec(c.W, c.H);
            const int nfr = 2 * c.radius + 1;
            std::vector<std::vector<mrd::PxF>> fr((size_t)nfr);
            for (int k = 0; k < nfr; ++k) {
                depthscene::Frame f;
                depthscene::Render(sp, (float)(k - c.radius) * c.cam_dx, &f);
                fr[(size_t)k] = depthscene::ToPxF(f, c.sigma, 100u + (uint32_t)k, 1.f + 0.04f * (float)(k - c.radius));  // exposure flicker
            }

            mrd::DepthArgs a;
            a.lw = (float)c.W;
            a.lh = (float)c.H;
            a.n = nfr;
            a.cur = c.radius;
            for (int k = 0; k < nfr; ++k) {
                const int o = k - c.radius;
                a.tw[k] = 1.f - (float)(o < 0 ? -o : o) / (float)(c.radius + 1);
                a.wx0[k] = 0.f;
                a.wy0[k] = 0.f;
            }
            a.show = c.show;
            a.near_is_white = c.near_white;
            a.contrast = 1.2f;
            a.gamma = 0.9f;
            const int ww = c.win_w ? c.win_w : c.W, wh = c.win_h ? c.win_h : c.H;
            a.layer_x0 = (float)c.win_x;
            a.layer_y0 = (float)c.win_y;
            a.origin_x = c.win_x;
            a.origin_y = c.win_y;

            // CPU.
            std::vector<mrd::ConstView<mrd::PxF>> cv((size_t)nfr);
            for (int k = 0; k < nfr; ++k)
                cv[(size_t)k] = mrd::ConstView<mrd::PxF>{fr[(size_t)k].data(), c.W, c.H, (std::ptrdiff_t)(c.W * sizeof(mrd::PxF))};
            std::vector<mrd::PxF> cdst((size_t)ww * wh);
            const mrd::View<mrd::PxF> cd{cdst.data(), ww, wh, (std::ptrdiff_t)(ww * sizeof(mrd::PxF))};
            mrd::DepthWork w;
            auto t0 = std::chrono::steady_clock::now();
            mrd::DepthAnalyze(cv.data(), a, w);
            mrd::DepthSynthesize(cv[(size_t)c.radius], a, w, cd);
            auto t1 = std::chrono::steady_clock::now();
            const double cpu_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

            // GPU: frames as BGRA float worlds, dst world.
            std::vector<MWorld*> fw((size_t)nfr);
            for (int k = 0; k < nfr; ++k) {
                gpu.Create(c.W, c.H, &fw[(size_t)k]);
                float* p = (float*)[fw[(size_t)k]->buf contents];
                for (size_t i = 0; i < (size_t)c.W * c.H; ++i) {
                    const mrd::PxF& s = fr[(size_t)k][i];
                    p[i * 4 + 0] = s.blue;
                    p[i * 4 + 1] = s.green;
                    p[i * 4 + 2] = s.red;
                    p[i * 4 + 3] = s.alpha;
                }
            }
            MWorld* dstw = nullptr;
            gpu.Create(ww, wh, &dstw);
            std::vector<const MWorld*> fwc(fw.begin(), fw.end());
            gpu.probed.clear();
            int rc = mrd::DepthGpuChain(gpu, a, fwc.data(), dstw, fw[(size_t)c.radius], c.win_x, c.win_y);
            double gpu_ms = gpu.last_gpu_ms, gpu_wall_ms = 0.0;
            if (rc) {
                std::printf("FAIL %s: GPU chain error\n", c.name);
                ++fails;
                continue;
            }
            if (is_bench) {  // a few more runs for a steadier GPU time (first includes pipeline warm-up)
                double best = gpu_ms, wall = 1e9;
                for (int r = 0; r < 4; ++r) {
                    auto g0 = std::chrono::steady_clock::now();
                    mrd::DepthGpuChain(gpu, a, fwc.data(), dstw, fw[(size_t)c.radius], c.win_x, c.win_y);
                    auto g1 = std::chrono::steady_clock::now();
                    best = std::min(best, gpu.last_gpu_ms);
                    wall = std::min(wall, std::chrono::duration<double, std::milli>(g1 - g0).count());
                }
                gpu_ms = best;
                gpu_wall_ms = wall;
                double cbest = cpu_ms;
                for (int r = 0; r < 2; ++r) {
                    mrd::DepthWork w2;
                    auto s0 = std::chrono::steady_clock::now();
                    mrd::DepthAnalyze(cv.data(), a, w2);
                    mrd::DepthSynthesize(cv[(size_t)c.radius], a, w2, cd);
                    auto s1 = std::chrono::steady_clock::now();
                    cbest = std::min(cbest, std::chrono::duration<double, std::milli>(s1 - s0).count());
                }
                std::printf("  BENCH %s: CPU %.1f ms/frame (1 thread), Metal %.1f ms/frame (GPU time; %.1f ms wall incl. scratch worlds + submit), %d-frame window\n",
                            c.name, cbest, gpu_ms, gpu_wall_ms, nfr);
            }

            // Stage-by-stage.
            const int wc = w.grid.wc, hc = w.grid.hc, nc = wc * hc;
            auto stage = [&](const char* nm, const std::vector<float>& cpu, const std::vector<float>& dev_, double over) {
                const Diff d = Compare(cpu, dev_, over);
                std::printf("    %-6s max %.3g  mean %.3g  frac>%.0e %.4f\n", nm, d.max, d.mean, over, d.frac_over);
                return d;
            };
            std::printf("%s  (grid cell %d, %dx%d cells, pairs %d, horizon %.3f)\n", c.name, w.grid.cell, wc, hc,
                        w.pairs_used, w.horizon);
            // S: A cells then stats.
            std::vector<float> cpuS, devS;
            const std::vector<float>& gS = gpu.probed["S"];
            for (int j = 0; j < hc; ++j)
                for (int i = 0; i < wc; ++i) {
                    const mrd::PxF& A = w.SA[(size_t)j * wc + i];
                    const mrd::DepthStat& B = w.SB[(size_t)j * wc + i];
                    const float cA[7] = {A.blue, A.green, A.red, A.alpha, B.var, B.g1, B.g2};
                    const float* gA = &gS[((size_t)j * 2 * wc + i) * 4];
                    const float* gB = &gS[((size_t)j * 2 * wc + wc + i) * 4];
                    const float dA[7] = {gA[0], gA[1], gA[2], gA[3], gB[0], gB[1], gB[2]};
                    for (int q = 0; q < 7; ++q) {
                        cpuS.push_back(cA[q]);
                        devS.push_back(dA[q]);
                    }
                }
            const Diff dS = stage("S", cpuS, devS, 1e-5);
            std::vector<float> cpuC, devC;
            const std::vector<float>& gC = gpu.probed["cue"];
            for (int j = 0; j < hc; ++j)
                for (int i = 0; i < wc; ++i) {
                    const mrd::DepthCue& q = w.cue[(size_t)j * wc + i];
                    for (int k = 0; k < 4; ++k) {
                        cpuC.push_back(q.f[k]);
                        devC.push_back(gC[((size_t)j * 3 * wc + i) * 4 + k]);
                        cpuC.push_back(q.c[k]);
                        devC.push_back(gC[((size_t)j * 3 * wc + wc + i) * 4 + k]);
                    }
                }
            const Diff dC = stage("cue", cpuC, devC, 1e-4);
            std::vector<float> cpuR, devR;
            const std::vector<float>& gR = gpu.probed["rows"];
            for (int j = 0; j < hc; ++j)
                for (int k = 0; k < mrd::kDepthRowCues; ++k) {
                    cpuR.push_back(w.rows[(size_t)j].b[k]);
                    devR.push_back(gR[((size_t)j * 3 + 0) * 4 + k]);
                    cpuR.push_back(w.rows[(size_t)j].n[k]);
                    devR.push_back(gR[((size_t)j * 3 + 1) * 4 + k]);
                    cpuR.push_back(w.rows[(size_t)j].sp[k]);
                    devR.push_back(gR[((size_t)j * 3 + 2) * 4 + k]);
                }
            const Diff dR = stage("rows", cpuR, devR, 1e-4);
            std::vector<float> cpuG = {w.horizon}, devG = {gpu.probed["glob"][0]};
            for (int k = 0; k < mrd::kDepthRowCues; ++k) {
                cpuG.push_back(w.calib.slope[k]);
                devG.push_back(gpu.probed["glob"][(size_t)(1 * 4 + k)]);
                cpuG.push_back(w.calib.trust[k]);
                devG.push_back(gpu.probed["glob"][(size_t)(2 * 4 + k)]);
            }
            const Diff dG = stage("glob", cpuG, devG, 1e-4);
            // The sky boundary rows (integers): a column whose smoothness sits exactly on the classifier's threshold
            // can land on the other side on a device whose last ulp differs, so a column or two may move.
            std::vector<float> cpuK, devK;
            for (int i = 0; i < wc; ++i) {
                cpuK.push_back(w.skyrow[(size_t)i]);
                devK.push_back(gpu.probed["glob"][(size_t)(3 + i) * 4]);
            }
            const Diff dK = stage("sky", cpuK, devK, 0.5);
            // The parallax pairs: exposure gain + the statistics (global motion, near axis, percentiles, confidence).
            std::vector<float> cpuP, devP;
            for (int q = 0; q < 2 && c.radius >= 1; ++q) {
                const mrd::DepthParStats& ps = w.pair_stats[q];
                const std::vector<float>& gst = gpu.probed[q == 0 ? "st0" : "st1"];
                const float cp[9] = {ps.gx, ps.gy, ps.ux, ps.uy, ps.lo, ps.range, ps.conf, ps.gain, ps.sim};
                const float dp[9] = {gst[0], gst[1], gst[2], gst[3], gst[4], gst[5], gst[6],
                                     gpu.probed[q == 0 ? "gain0" : "gain1"][0], gst[7]};
                for (int k = 0; k < 9; ++k) {
                    cpuP.push_back(cp[k]);
                    devP.push_back(dp[k]);
                }
            }
            const Diff dP = cpuP.empty() ? Diff{} : stage("pairs", cpuP, devP, 1e-4);
            std::vector<float> cpuN((size_t)nc), devN((size_t)nc);
            const std::vector<float>& gN = gpu.probed["near"];
            for (int q = 0; q < nc; ++q) {
                cpuN[(size_t)q] = w.near[(size_t)q];
                devN[(size_t)q] = gN[(size_t)q * 4];
            }
            const Diff dN = stage("near", cpuN, devN, 1e-3);

            // Exported map.
            const float* gd = (const float*)[dstw->buf contents];
            std::vector<float> cpuO, devO;
            const int nch = c.show == 1 ? 3 : 1;
            for (size_t i = 0; i < (size_t)ww * wh; ++i) {
                const mrd::PxF& s = cdst[i];
                const float cch[3] = {s.red, s.green, s.blue};
                const float dch[3] = {gd[i * 4 + 2], gd[i * 4 + 1], gd[i * 4 + 0]};
                for (int q = 0; q < nch; ++q) {
                    cpuO.push_back(cch[q]);
                    devO.push_back(dch[q]);
                }
            }
            const Diff dO = stage("out", cpuO, devO, 2.0 / 255.0);

            // Pass criteria: the integer stages and the cell statistics agree to float rounding; the
            // fused map and the export may differ where a histogram bin or a flow tie flips on the last ulp.
            bool ok = dS.max < 1e-4 && dC.max < 5e-3 && dR.frac_over < 0.01 && dP.max < 5e-3 && dG.max < 5e-2 && (dK.frac_over < 0.01 || dK.frac_over * (double)wc <= 1.0 + 1e-9) &&
                      dN.frac_over < 0.02 &&
                      dO.frac_over < 0.02 && dO.mean < 2e-3;
            std::printf("  %s\n", ok ? "OK" : "FAIL");
            if (!ok) ++fails;

            // The neural plan (mrd::DepthGpuChainNeural) against the CPU engine with the same backend: the same network on the
            // cells the Metal chain made (float ulps from the CPU's), so the near-ness grids agree to the bytes that round
            // differently. Skipped for the 1080p bench cases (it times the classical chain).
            if (!is_bench) {
                FakeNet fake;
                mrd::NeuralDepthBackend nb(&fake);
                std::vector<mrd::PxF> ndst((size_t)ww * wh);
                const mrd::View<mrd::PxF> nd{ndst.data(), ww, wh, (std::ptrdiff_t)(ww * sizeof(mrd::PxF))};
                mrd::DepthWork wn;
                mrd::DepthAnalyze(cv.data(), a, wn, &nb);
                mrd::DepthSynthesize(cv[(size_t)c.radius], a, wn, nd);
                MWorld* ndw = nullptr;
                gpu.Create(ww, wh, &ndw);
                gpu.probed.clear();
                int estimator = -1;
                const int nrc = mrd::DepthGpuChainNeural(gpu, a, fwc.data(), ndw, fw[(size_t)c.radius], c.win_x, c.win_y, nb, &estimator);
                bool nok = nrc == 0 && estimator == 1 && wn.estimator == 1;
                if (nok) {
                    std::vector<float> cpuNn((size_t)nc), devNn((size_t)nc);
                    const std::vector<float>& gNn = gpu.probed["near"];
                    for (int q = 0; q < nc; ++q) {
                        cpuNn[(size_t)q] = wn.near[(size_t)q];
                        devNn[(size_t)q] = gNn[(size_t)q * 4];
                    }
                    const Diff dNn = Compare(cpuNn, devNn, 1e-3);
                    const float* gdn = (const float*)[ndw->buf contents];
                    std::vector<float> cpuOn, devOn;
                    for (size_t i = 0; i < (size_t)ww * wh; ++i) {
                        const mrd::PxF& sx = ndst[i];
                        const float cch[3] = {sx.red, sx.green, sx.blue};
                        const float dch[3] = {gdn[i * 4 + 2], gdn[i * 4 + 1], gdn[i * 4 + 0]};
                        for (int q = 0; q < nch; ++q) {
                            cpuOn.push_back(cch[q]);
                            devOn.push_back(dch[q]);
                        }
                    }
                    const Diff dOn = Compare(cpuOn, devOn, 2.0 / 255.0);
                    std::printf("    neural near max %.3g mean %.3g | out max %.3g mean %.3g frac>2/255 %.4f\n", dNn.max, dNn.mean, dOn.max, dOn.mean,
                                dOn.frac_over);
                    nok = dNn.max < 5e-3 && dNn.mean < 1e-4 && dOn.frac_over < 0.005 && dOn.mean < 1e-3;
                } else {
                    std::printf("    neural plan: rc %d, estimator %d / %d\n", nrc, estimator, wn.estimator);
                }
                std::printf("  neural plan %s\n", nok ? "OK" : "FAIL");
                if (!nok) ++fails;
                gpu.Dispose(ndw);
            }

            // After every comparison above: the neural plan overwrites the probes ("near", "ab") and dstw.
#ifdef MRD_BUILD_MODELS_DIR
            // The plug-in's GPU path with the REAL network (MRD_DEPTH_BENCH=1, model built next to the plug-ins): the neural plan
            // (mrd::DepthGpuChainNeural: stage 1 on the device, the cells read back, the network, the near-ness grid written back,
            // the guided upsampling on the device). Wall clock of one whole frame: first = a fresh network (model load) and a window
            // none of whose frames was predicted; repeat = the same window again (every prediction remembered); next = the window
            // one frame on (one new prediction), which is what a sequential render pays for every frame.
            if (is_bench && nfr == 5) {
                const std::string mdl = std::string(MRD_BUILD_MODELS_DIR) + "/DepthAnythingV2SmallF16.mlmodelc";
                std::unique_ptr<mrd::DepthNet> net = aegl::MakeCoreMlDepthNet(mdl.c_str());
                mrd::NeuralDepthBackend nb(net.get());
                depthscene::Frame f6;
                depthscene::Render(sp, (float)(nfr - c.radius) * c.cam_dx, &f6);
                const std::vector<mrd::PxF> px6 = depthscene::ToPxF(f6, c.sigma, 100u + (uint32_t)nfr, 1.f + 0.04f * (float)(nfr - c.radius));
                MWorld* w6 = nullptr;
                gpu.Create(c.W, c.H, &w6);
                float* p6 = (float*)[w6->buf contents];
                for (size_t i = 0; i < (size_t)c.W * c.H; ++i) {
                    p6[i * 4 + 0] = px6[i].blue;
                    p6[i * 4 + 1] = px6[i].green;
                    p6[i * 4 + 2] = px6[i].red;
                    p6[i * 4 + 3] = px6[i].alpha;
                }
                std::vector<const MWorld*> win2(fwc.begin() + 1, fwc.end());
                win2.push_back(w6);
                auto run = [&](const std::vector<const MWorld*>& win, int* est) {
                    auto q0 = std::chrono::steady_clock::now();
                    const int r = mrd::DepthGpuChainNeural(gpu, a, win.data(), dstw, win[(size_t)c.radius], c.win_x, c.win_y, nb, est);
                    return std::pair<int, double>(r, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - q0).count());
                };
                int e1 = -1, e2 = -1, e3 = -1;
                const auto first = run(fwc, &e1);
                const auto again = run(fwc, &e2);
                const auto next = run(win2, &e3);
                if (first.first || again.first || next.first || e1 != 1 || e2 != 1 || e3 != 1) {
                    std::printf("FAIL %s: neural GPU plan rc %d %d %d, estimator %d %d %d (the model must be built: cmake --build build --target mrd_depth_model)\n",
                                c.name, first.first, again.first, next.first, e1, e2, e3);
                    ++fails;
                } else {
                    std::printf("  BENCH %s: neural plan (real network, readback + inference + upload + guided upsampling): first frame %.1f ms (model load %.0f ms, %d predictions), repeat %.1f ms, next frame %.1f ms; classical Metal %.1f ms wall\n",
                                c.name, first.second, aegl::DepthAiStatsOf(net.get()).load_ms, (int)nfr, again.second, next.second, gpu_wall_ms);
                }
                gpu.Dispose(w6);
            }
#endif

            for (MWorld* m : fw) gpu.Dispose(m);
            gpu.Dispose(dstw);
        }
        std::printf("%s\n", fails ? "FAILED" : "PASSED");
        return fails ? 1 : 0;
    }
}
