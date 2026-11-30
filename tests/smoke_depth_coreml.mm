// The Core ML depth backend (aegl/src/depth_coreml.mm) against a direct run of the model, without After Effects.
//
// What the plug-ins use is aegl::SharedDepthNet (the process-wide engine: one model, serialized predictions, outputs
// remembered by the input picture) behind mrd::NeuralDepthBackend. This test drives the very same objects and checks them
// against code of its own that talks to Core ML directly (DirectNet below: it shares nothing with depth_coreml.mm):
//
//   missing model   the shared engine and a private one say so (state, status), never become ready, never throw; the neural
//                   backend over them runs the classical estimator and says so (DepthWork::estimator 2), bit for bit
//   model there     the engine loads (the missing-model state is retried after a pause), its predictions equal the direct
//                   run's, a repeated picture is a cache hit with the identical map, 4 pictures x 8 threads at once predict
//                   each picture exactly once with the single-threaded result
//   plug-in path    aegl::DepthEstimator(kDepthSrcAI) (what every effect with Estimated (AI) builds) through mrd::DepthRender
//                   equals the neural backend over the direct net, on a 5-frame window at 480 x 270 and a frame at 1920 x 1080
//   sanity          the estimate is finite and ranks the synthetic ground truth (a loose floor, the measurements are
//                   tests/bench_depth_ai.mm / docs/DEPTH_ENGINE.md: the network was not trained on these scenes)
//
// The model: $MRD_DEPTH_MODEL_DIR (the .mlmodelc itself or the folder holding it), else the build's plugins/Models. Absent:
// the test is SKIPPED (exit code 77, ctest SKIP_RETURN_CODE) rather than failed.
#import <CoreML/CoreML.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <filesystem>
#include <unistd.h>
#include <thread>
#include <vector>

#include "aegl/depth_coreml.h"
#include "aegl/depth_source.h"
#include "depth_scenes.h"
#include "mrd/depth.h"
#include "mrd/depth_net.h"

using namespace mrd;

namespace {

int g_checks = 0, g_fail = 0;

bool Check(bool ok, const char* what, double a = 0.0, double b = 0.0) {
    ++g_checks;
    if (!ok) {
        ++g_fail;
        std::printf("FAIL: %s (%.6g, %.6g)\n", what, a, b);
    }
    return ok;
}

double NowS() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

bool IsDir(const std::string& p) {
    struct stat st;
    return ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// The model's folder (the .mlmodelc itself) or "".
std::string FindModel() {
    const char* e = std::getenv("MRD_DEPTH_MODEL_DIR");
    if (e && e[0]) {
        std::string s = e;
        if (s.size() > 9 && s.compare(s.size() - 9, 9, ".mlmodelc") == 0) return IsDir(s) ? s : std::string();
        s += "/DepthAnythingV2SmallF16.mlmodelc";
        return IsDir(s) ? s : std::string();
    }
#ifdef MRD_BUILD_MODELS_DIR
    const std::string s = std::string(MRD_BUILD_MODELS_DIR) + "/DepthAnythingV2SmallF16.mlmodelc";
    if (IsDir(s)) return s;
#endif
    return std::string();
}

// A direct run of the model: Core ML only, none of aegl's code. Not shared, not cached, one prediction at a time.
class DirectNet final : public DepthNet {
public:
    explicit DirectNet(const std::string& path) {
        MLModelConfiguration* cfg = [[MLModelConfiguration alloc] init];
        cfg.computeUnits = MLComputeUnitsAll;
        NSError* err = nil;
        model_ = [MLModel modelWithContentsOfURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()] isDirectory:YES]
                                   configuration:cfg
                                           error:&err];
        if (model_) {
            for (NSString* k in model_.modelDescription.inputDescriptionsByName) in_ = k;
            for (NSString* k in model_.modelDescription.outputDescriptionsByName) out_ = k;
        }
    }
    const char* Name() const override { return "direct Core ML"; }
    bool Ready() const override { return model_ != nil; }
    const char* Status() const override { return model_ ? "" : "not loaded"; }
    bool Predict(const std::uint8_t* bgra, float* out) const override {
        std::lock_guard<std::mutex> lk(mu_);
        CVPixelBufferRef pb = nullptr;
        if (CVPixelBufferCreate(kCFAllocatorDefault, kNetW, kNetH, kCVPixelFormatType_32BGRA, nullptr, &pb) != kCVReturnSuccess) return false;
        CVPixelBufferLockBaseAddress(pb, 0);
        for (int y = 0; y < kNetH; ++y)
            std::memcpy((std::uint8_t*)CVPixelBufferGetBaseAddress(pb) + (size_t)y * CVPixelBufferGetBytesPerRow(pb),
                        bgra + (size_t)y * kNetW * 4, (size_t)kNetW * 4);
        CVPixelBufferUnlockBaseAddress(pb, 0);
        NSError* err = nil;
        MLDictionaryFeatureProvider* fp =
            [[MLDictionaryFeatureProvider alloc] initWithDictionary:@{in_ : [MLFeatureValue featureValueWithPixelBuffer:pb]} error:&err];
        id<MLFeatureProvider> res = fp ? [model_ predictionFromFeatures:fp error:&err] : nil;
        CFRelease(pb);
        if (!res) return false;
        CVPixelBufferRef ob = [res featureValueForName:out_].imageBufferValue;
        if (!ob || (int)CVPixelBufferGetWidth(ob) != kNetW || (int)CVPixelBufferGetHeight(ob) != kNetH) return false;
        const OSType fmt = CVPixelBufferGetPixelFormatType(ob);
        CVPixelBufferLockBaseAddress(ob, kCVPixelBufferLock_ReadOnly);
        const std::uint8_t* base = (const std::uint8_t*)CVPixelBufferGetBaseAddress(ob);
        const size_t rb = CVPixelBufferGetBytesPerRow(ob);
        bool ok = true;
        for (int y = 0; y < kNetH && ok; ++y)
            for (int x = 0; x < kNetW; ++x) {
                const std::uint8_t* p = base + (size_t)y * rb;
                if (fmt == kCVPixelFormatType_OneComponent16Half) {
                    const __fp16* h = (const __fp16*)p;
                    out[(size_t)y * kNetW + x] = (float)h[x];
                } else if (fmt == kCVPixelFormatType_OneComponent32Float) {
                    out[(size_t)y * kNetW + x] = ((const float*)p)[x];
                } else {
                    ok = false;
                    break;
                }
            }
        CVPixelBufferUnlockBaseAddress(ob, kCVPixelBufferLock_ReadOnly);
        return ok;
    }

private:
    MLModel* model_ = nil;
    NSString *in_ = nil, *out_ = nil;
    mutable std::mutex mu_;
};

// A scene frame as the network's own BGRA8 input (stretched to 518 x 392: any picture will do for engine-vs-direct).
std::vector<std::uint8_t> NetPicture(const depthscene::Spec& sp, float cam_x) {
    depthscene::Frame f;
    depthscene::Render(sp, cam_x, &f);
    std::vector<std::uint8_t> in((size_t)kNetW * kNetH * 4);
    for (int y = 0; y < kNetH; ++y)
        for (int x = 0; x < kNetW; ++x) {
            const int sx = std::min(f.W - 1, x * f.W / kNetW), sy = std::min(f.H - 1, y * f.H / kNetH);
            std::uint8_t* p = &in[((size_t)y * kNetW + x) * 4];
            const float* c = &f.rgb[((size_t)sy * f.W + sx) * 3];
            for (int k = 0; k < 3; ++k) p[2 - k] = (std::uint8_t)(std::min(1.f, std::max(0.f, c[k])) * 255.f + 0.5f);
            p[3] = 255;
        }
    return in;
}

struct Clip {
    int W = 0, H = 0;
    std::vector<std::vector<Px8>> px;
    std::vector<depthscene::Frame> truth;
};

Clip MakeClip(const depthscene::Spec& sp, int n, float step) {
    Clip c;
    c.W = sp.W;
    c.H = sp.H;
    for (int k = 0; k < n; ++k) {
        depthscene::Frame f;
        depthscene::Render(sp, step * (float)k, &f);
        c.px.push_back(depthscene::ToPx8(f, 0.f, 500u + (std::uint32_t)k, 1.f));
        c.truth.push_back(std::move(f));
    }
    return c;
}

// The exported near-ness (near = white) of frame `cur` over a window of 2 * radius + 1 frames, with `be` (null: classical).
std::vector<float> Estimate(const Clip& c, int cur, int radius, const DepthBackend* be, int* estimator = nullptr) {
    DepthArgs a;
    a.lw = (float)c.W;
    a.lh = (float)c.H;
    a.n = 2 * radius + 1;
    a.cur = radius;
    a.near_is_white = 1;
    ConstView<Px8> v[kDepthMaxFrames];
    for (int k = 0; k < a.n; ++k) {
        const int f = cur + k - radius;
        a.tw[k] = 0.f;
        a.wx0[k] = a.wy0[k] = 0.f;
        if (f >= 0 && f < (int)c.px.size()) {
            v[k] = ConstView<Px8>{c.px[(size_t)f].data(), c.W, c.H, (std::ptrdiff_t)(c.W * sizeof(Px8))};
            a.tw[k] = 1.f - (float)std::abs(k - radius) / (float)(radius + 1);
        }
    }
    std::vector<PxF> out((size_t)c.W * c.H);
    View<PxF> dst{out.data(), c.W, c.H, (std::ptrdiff_t)(c.W * sizeof(PxF))};
    DepthWork w;
    DepthAnalyze<Px8>(v, a, w, be);
    DepthSynthesize<Px8, PxF>(v[radius], a, w, dst);
    if (estimator) *estimator = w.estimator;
    std::vector<float> r(out.size());
    for (size_t i = 0; i < out.size(); ++i) r[i] = out[i].red;
    return r;
}

double MaxDiff(const std::vector<float>& a, const std::vector<float>& b) {
    double m = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) m = std::max(m, (double)std::fabs(a[i] - b[i]));
    return a.size() == b.size() ? m : 1e9;
}

double Spearman(const std::vector<float>& near, const depthscene::Frame& t, bool skip_sky) {
    std::vector<float> n, g;
    for (size_t i = 0; i < near.size(); ++i) {
        if (skip_sky && t.z[i] >= 9999.f) continue;
        n.push_back(near[i]);
        g.push_back(1.f / t.z[i]);
    }
    return depthscene::Spearman(n, g);
}

}  // namespace

int main() {
    @autoreleasepool {
        const std::string model = FindModel();
        if (model.empty()) {
            std::printf("SKIP: the depth model (DepthAnythingV2SmallF16.mlmodelc) is not built next to the plug-ins and $MRD_DEPTH_MODEL_DIR is not set\n");
            return 77;
        }
        std::printf("model: %s\n", model.c_str());

        const depthscene::Spec sp = depthscene::DefaultSpec(480, 270);
        const Clip clip = MakeClip(sp, 5, 0.10f);

        // ---------------------------------------------------------------- the model is missing (shared engine, first)
        // The process-wide engine loads once and keeps loaded, so this has to come before anything touches it with the model.
        {
            setenv("MRD_DEPTH_MODEL_DIR", "/nonexistent/meridian-depth-model", 1);
            aegl::SharedDepthNet shared;
            Check(aegl::DepthAiStateNow() == aegl::kDepthAiNotFound, "missing: DepthAiStateNow says not found", (double)aegl::DepthAiStateNow());
            Check(!shared.Ready(), "missing: the shared net is not ready");
            Check(std::strlen(shared.Status()) > 0, "missing: the shared net has a status text");
            Check(std::strlen(aegl::DepthAiStatusLine(aegl::DepthAiStateNow())) > 0, "missing: the UI status line is not empty");
            std::vector<std::uint8_t> pic((size_t)kNetW * kNetH * 4, 128);
            std::vector<float> out((size_t)kNetW * kNetH);
            Check(!shared.Predict(pic.data(), out.data()), "missing: Predict fails (no crash, no hang)");
            Check(aegl::DepthAiDescribe().find("searched") != std::string::npos, "missing: the report lists the folders searched");

            // The plug-in path with no model: Estimated (AI) renders the classical estimate, exactly, and says so.
            const aegl::DepthEstimator est(aegl::kDepthSrcAI);
            Check(est.Cpu() != nullptr && est.Gpu() == nullptr, "missing: the CPU path has the neural backend, the GPU path falls back to the classical chain");
            int estimator = -1;
            const std::vector<float> ai = Estimate(clip, 2, 2, est.Cpu(), &estimator);
            const std::vector<float> classic = Estimate(clip, 2, 2, nullptr);
            Check(estimator == 2, "missing: DepthWork::estimator says the classical estimator ran in place of the network", estimator);
            Check(MaxDiff(ai, classic) == 0.0, "missing: Estimated (AI) is bit-identical to Estimated (Classic)", MaxDiff(ai, classic));

            // A private engine pointed at nothing: the same.
            auto priv = aegl::MakeCoreMlDepthNet("/nonexistent/meridian-depth-model/DepthAnythingV2SmallF16.mlmodelc");
            Check(priv && !priv->Ready() && std::strlen(priv->Status()) > 0 && !priv->Predict(pic.data(), out.data()), "missing: a private engine is not ready and fails cleanly");
            // A folder that exists but holds no model, and a file that is no model: not ready, no throw.
            auto bad = aegl::MakeCoreMlDepthNet("/tmp");
            Check(bad && !bad->Ready() && !bad->Predict(pic.data(), out.data()), "a folder that is no model is not ready and fails cleanly");
            // A damaged model folder (review of feat/depth-ai: a missing / empty / truncated model.mil made Core ML's
            // loader dereference null, a SIGSEGV that takes the host down): every copy that does not match its
            // MeridianModel.sha256 manifest is refused before Core ML sees it — not ready, a reason, no crash.
            {
                namespace fs = std::filesystem;
                const fs::path tmp = fs::temp_directory_path() / ("mrd_damaged_model_" + std::to_string(getpid()));
                struct Case { const char* name; int kind; };
                const Case cases[] = {{"model.mil deleted", 0}, {"model.mil empty", 1}, {"model.mil cut to 90%", 2},
                                      {"model.mil cut to 50%", 3}, {"weight.bin altered", 4}, {"manifest deleted", 5},
                                      {"manifest lists no model.mil", 6}};
                for (const Case& c : cases) {
                    std::error_code ec;
                    fs::remove_all(tmp, ec);
                    fs::create_directories(tmp, ec);
                    const fs::path d = tmp / "DepthAnythingV2SmallF16.mlmodelc";
                    fs::copy(model, d, fs::copy_options::recursive, ec);
                    if (!Check(!ec, "damaged: copying the model failed")) break;
                    const fs::path mil = d / "model.mil", man = d / "MeridianModel.sha256";
                    const auto mil_size = fs::file_size(mil, ec);
                    switch (c.kind) {
                        case 0: fs::remove(mil, ec); break;
                        case 1: fs::resize_file(mil, 0, ec); break;
                        case 2: fs::resize_file(mil, mil_size * 9 / 10, ec); break;
                        case 3: fs::resize_file(mil, mil_size / 2, ec); break;
                        case 4: {
                            FILE* f = std::fopen((d / "weights" / "weight.bin").c_str(), "r+b");
                            if (f) { std::fseek(f, 1000, SEEK_SET); std::fputs("XXXX", f); std::fclose(f); }
                            break;
                        }
                        case 5: fs::remove(man, ec); break;
                        default: {  // keep every line but model.mil's
                            std::string kept, line;
                            FILE* f = std::fopen(man.c_str(), "r");
                            char buf[512];
                            while (f && std::fgets(buf, sizeof(buf), f)) { line = buf; if (line.find("./model.mil") == std::string::npos) kept += line; }
                            if (f) std::fclose(f);
                            f = std::fopen(man.c_str(), "w");
                            if (f) { std::fputs(kept.c_str(), f); std::fclose(f); }
                            break;
                        }
                    }
                    auto dmg = aegl::MakeCoreMlDepthNet(d.c_str());
                    const bool ready = dmg && dmg->Ready();
                    Check(dmg && !ready && !dmg->Predict(pic.data(), out.data()) && std::strlen(dmg->Status()) > 0,
                          (std::string("damaged (") + c.name + "): the copy must be refused cleanly").c_str());
                    std::printf("  damaged model, %-28s refused: %s\n", c.name, ready ? "NO" : "yes");
                }
                // The intact copy (manifest and all) still loads: the check refuses only what does not match.
                std::error_code ec;
                fs::remove_all(tmp, ec);
                fs::create_directories(tmp, ec);
                fs::copy(model, tmp / "DepthAnythingV2SmallF16.mlmodelc", fs::copy_options::recursive, ec);
                auto intact = aegl::MakeCoreMlDepthNet((tmp / "DepthAnythingV2SmallF16.mlmodelc").c_str());
                Check(intact && intact->Ready(), "an intact copy of the model (with its manifest) loads");
                intact.reset();
                fs::remove_all(tmp, ec);
            }
            std::printf("missing-model checks done (%d checks, %d failures so far)\n", g_checks, g_fail);
        }

        // ---------------------------------------------------------------- the model is there
        setenv("MRD_DEPTH_MODEL_DIR", model.c_str(), 1);  // this binary is no .plugin: the engine is told where the model is
        std::this_thread::sleep_for(std::chrono::milliseconds(2300));  // a missing model is looked for again after 2 s
        aegl::SharedDepthNet shared;
        Check(aegl::DepthAiStateNow() == aegl::kDepthAiFound, "found: DepthAiStateNow says found (not loaded yet)", (double)aegl::DepthAiStateNow());
        const double t_load = NowS();
        const bool ready = shared.Ready();
        const double load_s = NowS() - t_load;
        std::printf("shared engine: first Ready() (load) %.2f s\n", load_s);
        if (!Check(ready, "found: the shared net loads")) {
            std::printf("%s\n", aegl::DepthAiDescribe().c_str());
            std::printf("FAILED - %d checks, %d failures\n", g_checks, g_fail);
            return 1;
        }
        Check(aegl::DepthAiStateNow() == aegl::kDepthAiReady, "loaded: DepthAiStateNow says ready");
        Check(std::strlen(shared.Status()) == 0, "loaded: no status text");
        const DirectNet direct(model);
        if (!Check(direct.Ready(), "the direct Core ML run loads")) return 1;

        // The engine's predictions equal a direct run's, picture by picture.
        std::vector<std::vector<std::uint8_t>> pics;
        for (int i = 0; i < 4; ++i) pics.push_back(NetPicture(sp, 0.25f * (float)i + 1.f));
        std::vector<float> ref[4];
        const aegl::DepthAiStats s0 = aegl::DepthAiStatsOf(nullptr);
        double worst = 0.0;
        for (int i = 0; i < 4; ++i) {
            ref[i].assign((size_t)kNetW * kNetH, 0.f);
            std::vector<float> got((size_t)kNetW * kNetH, 0.f), dir((size_t)kNetW * kNetH, 0.f);
            if (!Check(shared.Predict(pics[(size_t)i].data(), got.data()), "the shared net predicts") ||
                !Check(direct.Predict(pics[(size_t)i].data(), dir.data()), "the direct run predicts"))
                continue;
            ref[i] = got;
            const double d = MaxDiff(got, dir);
            worst = std::max(worst, d);
            const auto mm = std::minmax_element(got.begin(), got.end());
            Check(std::isfinite(*mm.first) && std::isfinite(*mm.second) && *mm.second > *mm.first, "the map is finite and not flat", *mm.first, *mm.second);
        }
        std::printf("shared engine vs direct Core ML run: max difference %.3g over 4 pictures (map range 0..1)\n", worst);
        Check(worst <= 2e-3, "the engine's predictions equal a direct run's", worst);
        const aegl::DepthAiStats s1 = aegl::DepthAiStatsOf(nullptr);
        Check(s1.predictions - s0.predictions == 4, "four distinct pictures = four predictions", (double)(s1.predictions - s0.predictions));
        std::printf("a prediction: %.1f ms (last)\n", s1.last_ms);

        // A repeated picture is remembered: a cache hit, the identical map.
        {
            std::vector<float> again((size_t)kNetW * kNetH);
            Check(shared.Predict(pics[2].data(), again.data()), "repeat predicts");
            const aegl::DepthAiStats s2 = aegl::DepthAiStatsOf(nullptr);
            Check(s2.predictions == s1.predictions && s2.cache_hits == s1.cache_hits + 1, "a repeated picture is a cache hit, not a prediction");
            Check(MaxDiff(again, ref[2]) == 0.0, "the remembered map is identical to the predicted one");
        }

        // Many threads, new pictures: each is predicted once and every thread gets the single-threaded result.
        {
            std::vector<std::vector<std::uint8_t>> fresh;
            for (int i = 0; i < 4; ++i) fresh.push_back(NetPicture(sp, 0.31f * (float)i + 7.f));
            const aegl::DepthAiStats a0 = aegl::DepthAiStatsOf(nullptr);
            std::vector<std::vector<float>> results(8 * 4, std::vector<float>((size_t)kNetW * kNetH, -1.f));
            std::vector<int> oks(8 * 4, 0);
            std::vector<std::thread> th;
            for (int t = 0; t < 8; ++t)
                th.emplace_back([&, t]() {
                    for (int r = 0; r < 4; ++r) {
                        const int i = (t + r) % 4;
                        aegl::SharedDepthNet net;  // every thread makes its own handle: they all reach the one engine
                        oks[(size_t)t * 4 + (size_t)r] = net.Predict(fresh[(size_t)i].data(), results[(size_t)t * 4 + (size_t)r].data()) ? 1 : 0;
                    }
                });
            for (std::thread& x : th) x.join();
            const aegl::DepthAiStats a1 = aegl::DepthAiStatsOf(nullptr);
            Check(a1.predictions - a0.predictions == 4, "8 threads x 4 pictures: each picture predicted exactly once", (double)(a1.predictions - a0.predictions));
            bool all_ok = true;
            double worst_t = 0.0;
            for (int t = 0; t < 8; ++t)
                for (int r = 0; r < 4; ++r) {
                    const int i = (t + r) % 4;
                    all_ok = all_ok && oks[(size_t)t * 4 + (size_t)r] == 1;
                    std::vector<float> one((size_t)kNetW * kNetH);
                    // the single-threaded result: a remembered map (a cache hit), equal to what the threads got
                    shared.Predict(fresh[(size_t)i].data(), one.data());
                    worst_t = std::max(worst_t, MaxDiff(one, results[(size_t)t * 4 + (size_t)r]));
                }
            Check(all_ok, "every threaded prediction succeeded");
            Check(worst_t == 0.0, "threaded predictions equal the single-threaded result", worst_t);
        }

        // A private engine is separate: its own cache, the same predictions.
        {
            auto priv = aegl::MakeCoreMlDepthNet(model.c_str());
            std::vector<float> a((size_t)kNetW * kNetH), b((size_t)kNetW * kNetH);
            Check(priv && priv->Ready() && priv->Predict(pics[0].data(), a.data()), "a private engine loads and predicts");
            Check(MaxDiff(a, ref[0]) <= 2e-3, "the private engine agrees with the shared one", MaxDiff(a, ref[0]));
            Check(aegl::DepthAiStatsOf(priv.get()).predictions == 1, "the private engine counts its own predictions");
            (void)b;
        }

        // Odd pictures: all black, all white, noise. Finite maps, no crash.
        {
            std::vector<float> out((size_t)kNetW * kNetH);
            std::vector<std::uint8_t> black((size_t)kNetW * kNetH * 4, 0), white((size_t)kNetW * kNetH * 4, 255), noise((size_t)kNetW * kNetH * 4);
            for (size_t i = 0; i < noise.size(); ++i) noise[i] = (std::uint8_t)((i * 2654435761u) >> 24);
            for (const std::vector<std::uint8_t>* p : {&black, &white, &noise}) {
                const bool ok = shared.Predict(p->data(), out.data());
                bool fin = ok;
                for (float v : out) fin = fin && std::isfinite(v);
                Check(ok && fin, "black / white / noise: a finite map");
            }
        }

        // ---------------------------------------------------------------- the plug-in path against the direct net
        {
            const DirectNet dnet(model);
            const NeuralDepthBackend direct_be(&dnet);
            const aegl::DepthEstimator est(aegl::kDepthSrcAI);
            Check(est.Ai() && est.Cpu() != nullptr && est.Gpu() != nullptr, "ready: both paths get the neural backend");
            int e_plug = -1, e_dir = -1;
            const std::vector<float> plug = Estimate(clip, 2, 2, est.Cpu(), &e_plug);
            const std::vector<float> dir = Estimate(clip, 2, 2, &direct_be, &e_dir);
            const std::vector<float> classic = Estimate(clip, 2, 2, nullptr);
            const double d = MaxDiff(plug, dir);
            std::printf("480 x 270, 5 frames: plug-in path vs direct run max difference %.3g (estimator %d / %d)\n", d, e_plug, e_dir);
            Check(e_plug == 1 && e_dir == 1, "the neural estimator ran (DepthWork::estimator 1)");
            Check(d <= 5e-3, "the plug-in path equals the neural backend over the direct run", d);
            Check(MaxDiff(plug, classic) > 0.01, "Estimated (AI) differs from Estimated (Classic)", MaxDiff(plug, classic));
            const double all = Spearman(plug, clip.truth[2], false), nonsky = Spearman(plug, clip.truth[2], true);
            std::printf("rank correlation with 1 / Z: AI %.3f (non-sky %.3f), Classic %.3f (non-sky %.3f)\n", all, nonsky,
                        Spearman(classic, clip.truth[2], false), Spearman(classic, clip.truth[2], true));
            Check(all >= 0.85 && nonsky >= 0.75, "the AI estimate ranks the synthetic ground truth (a loose floor)", all, nonsky);

            // 1920 x 1080, one frame: the plug-in path vs the direct run, and the cost of the whole path (cold: the pictures are new).
            const depthscene::Spec hd = depthscene::DefaultSpec(1920, 1080);
            const Clip hclip = MakeClip(hd, 1, 0.f);
            double t0 = NowS();
            int e1 = -1;
            const std::vector<float> hp = Estimate(hclip, 0, 0, est.Cpu(), &e1);
            const double ms_plug = (NowS() - t0) * 1000.0;
            const std::vector<float> hd_dir = Estimate(hclip, 0, 0, &direct_be);
            t0 = NowS();
            Estimate(hclip, 0, 0, est.Cpu());
            const double ms_again = (NowS() - t0) * 1000.0;
            t0 = NowS();
            Estimate(hclip, 0, 0, nullptr);
            const double ms_classic = (NowS() - t0) * 1000.0;
            std::printf("1920 x 1080, one frame, CPU path: AI %.0f ms (new picture), %.0f ms (remembered), Classic %.0f ms; plug-in vs direct max diff %.3g\n",
                        ms_plug, ms_again, ms_classic, MaxDiff(hp, hd_dir));
            Check(e1 == 1, "1080p: the neural estimator ran", e1);
            Check(MaxDiff(hp, hd_dir) <= 5e-3, "1080p: the plug-in path equals the direct run", MaxDiff(hp, hd_dir));
            Check(Spearman(hp, hclip.truth[0], false) >= 0.85, "1080p: ranks the ground truth", Spearman(hp, hclip.truth[0], false));
        }
        std::printf("%s - %d checks, %d failures\n", g_fail ? "FAILED" : "PASSED", g_checks, g_fail);
        return g_fail ? 1 : 0;
    }
}
