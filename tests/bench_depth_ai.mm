// The measurements behind the neural depth backend (docs/DEPTH_ENGINE.md "The neural backend"): rank correlation with the
// synthetic scenes' ground truth, frame-to-frame stability, and speed, for the design choices of mrd/depth_net.h (how the
// grid is shown to the network, one prediction per frame or one of the stabilized frame, the normalization range), against
// the classical estimator. Not a test (no pass / fail; it needs the model): `tests/smoke_depth_coreml.mm` is the test.
//
//   build/tests/bench_depth_ai [all | aspect | stability | speed]
//   build/tests/bench_depth_ai real <out-dir> <frame0.ppm> <frame1.ppm> ...   (a visual check on real footage, see RealFootage)
//
// The model folder: $MRD_DEPTH_MODEL_DIR, else the build's plugins/Models.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "aegl/depth_coreml.h"
#include "depth_scenes.h"
#include "mrd/depth.h"
#include "mrd/depth_net.h"

using namespace mrd;

namespace {

double NowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

struct Clip {
    int W = 0, H = 0;
    std::vector<std::vector<Px8>> px;     // frames
    std::vector<depthscene::Frame> truth;  // per frame ground truth
};

// n frames of the scene, the camera moving `step` m a frame, sensor noise sigma, +-flicker exposure gain, 8-bit.
Clip MakeClip(const depthscene::Spec& sp, int n, float step, float sigma, float flicker, bool flip = false, float base_gain = 1.f) {
    Clip c;
    c.W = sp.W;
    c.H = sp.H;
    for (int k = 0; k < n; ++k) {
        depthscene::Frame f;
        depthscene::Render(sp, step * (float)k, &f);
        if (flip) {  // the same picture upside down
            for (int y = 0; y < f.H / 2; ++y)
                for (int x = 0; x < f.W; ++x) {
                    for (int i = 0; i < 3; ++i) std::swap(f.rgb[((size_t)y * f.W + x) * 3 + i], f.rgb[((size_t)(f.H - 1 - y) * f.W + x) * 3 + i]);
                    std::swap(f.z[(size_t)y * f.W + x], f.z[(size_t)(f.H - 1 - y) * f.W + x]);
                }
        }
        const float gain = base_gain * (1.f + flicker * (((k * 7) % 5) - 2) / 2.f);  // deterministic +-flicker pattern
        c.px.push_back(depthscene::ToPx8(f, sigma, 1000u + (uint32_t)k * 17u, gain));
        c.truth.push_back(std::move(f));
    }
    return c;
}

// The exported near-ness of frame `cur` with a window of `radius` frames each side, near = white.
std::vector<float> Estimate(const Clip& c, int cur, int radius, const DepthBackend* be, double* ms = nullptr) {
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
    const double t0 = NowMs();
    DepthRender<Px8, PxF>(v, a, dst, be);
    if (ms) *ms = NowMs() - t0;
    std::vector<float> r(out.size());
    for (size_t i = 0; i < out.size(); ++i) r[i] = out[i].red;
    return r;
}

void Score(const std::vector<float>& near, const depthscene::Frame& t, double* all, double* nonsky) {
    std::vector<float> gt(near.size()), n2, g2;
    for (size_t i = 0; i < near.size(); ++i) {
        gt[i] = 1.f / t.z[i];
        if (t.z[i] < 9999.f) {
            n2.push_back(near[i]);
            g2.push_back(gt[i]);
        }
    }
    *all = depthscene::Spearman(near, gt);
    *nonsky = depthscene::Spearman(n2, g2);
}

double MeanAbsDiff(const std::vector<float>& a, const std::vector<float>& b) {
    double s = 0;
    for (size_t i = 0; i < a.size(); ++i) s += std::fabs(a[i] - b[i]);
    return s / (double)a.size();
}

// Experiment: two overlapping square tiles of a wide grid, each fitted to the network, merged by aligning the second to the
// first on the overlap (a least-squares scale and shift) and feathering across it. Costs two predictions a frame; measured
// against stretching / fitting the whole grid to see whether the aspect handling needs it. Not in the shipped backend.
class TileBackend final : public DepthBackend {
public:
    explicit TileBackend(const DepthNet* net) : net_(net), classical_(MakeClassicalDepthBackend()) {}
    const char* Name() const override { return "tiles"; }
    void EstimateWork(const DepthArgs& a, DepthWork& w) const override {
        const int wc = w.grid.wc, hc = w.grid.hc;
        const size_t nc = (size_t)wc * hc;
        if (wc <= hc) {
            classical_->EstimateWork(a, w);
            return;
        }
        const int tw = hc, ov = 2 * tw - wc;  // two hc x hc tiles overlapping by ov columns
        const PxF* cells = w.A[w.cur].data();
        std::vector<float> tile[2];
        for (int t = 0; t < 2; ++t) {
            const int x0 = t == 0 ? 0 : wc - tw;
            std::vector<PxF> sub((size_t)tw * hc);
            for (int j = 0; j < hc; ++j)
                for (int i = 0; i < tw; ++i) sub[(size_t)j * tw + i] = cells[(size_t)j * wc + x0 + i];
            const NetLayout lay = NetLayoutFor(tw, hc, kNetFit);
            std::vector<uint8_t> in((size_t)kNetW * kNetH * 4);
            std::vector<float> d((size_t)kNetW * kNetH);
            tile[t].assign((size_t)tw * hc, 0.f);
            NetPack(sub.data(), tw, hc, lay, in.data());
            net_->Predict(in.data(), d.data());
            NetUnpack(d.data(), tw, hc, lay, tile[t].data());
            const NetRange r = NetRangeOf(tile[t].data(), nullptr, tile[t].size(), 0.01f, 0.99f);
            for (float& v : tile[t]) v = NetNormalize(v, r);
        }
        // align tile 1 to tile 0 on the overlap: v0 ~ s * v1 + b
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int n = 0;
        for (int j = 0; j < hc; ++j)
            for (int i = 0; i < ov; ++i) {
                const double v0 = tile[0][(size_t)j * tw + (wc - tw) + i], v1 = tile[1][(size_t)j * tw + i];
                sx += v1;
                sy += v0;
                sxx += v1 * v1;
                sxy += v1 * v0;
                ++n;
            }
        const double den = n * sxx - sx * sx;
        const double sc = den > 1e-9 ? (n * sxy - sx * sy) / den : 1.0, bi = (sy - sc * sx) / n;
        w.near.assign(nc, 0.f);
        for (int j = 0; j < hc; ++j)
            for (int i = 0; i < wc; ++i) {
                const bool in0 = i < tw, in1 = i >= wc - tw;
                const float v0 = in0 ? tile[0][(size_t)j * tw + i] : 0.f;
                const float v1 = in1 ? (float)(sc * tile[1][(size_t)j * tw + (i - (wc - tw))] + bi) : 0.f;
                float v;
                if (in0 && in1) {
                    const float t = (float)(i - (wc - tw) + 0.5f) / (float)ov;
                    v = (1.f - t) * v0 + t * v1;
                } else {
                    v = in0 ? v0 : v1;
                }
                w.near[(size_t)j * wc + i] = v;
            }
        const NetRange r = NetRangeOf(w.near.data(), nullptr, nc, 0.01f, 0.99f);
        for (float& v : w.near) v = NetNormalize(v, r);
        w.estimator = 1;
    }

private:
    const DepthNet* net_;
    std::unique_ptr<DepthBackend> classical_;
};

struct Variant {
    const char* name;
    const DepthBackend* be;
};

const char* Dir() {
    const char* e = std::getenv("MRD_DEPTH_MODEL_DIR");
#ifdef MRD_BUILD_MODELS_DIR
    static const std::string d = std::string(MRD_BUILD_MODELS_DIR) + "/DepthAnythingV2SmallF16.mlmodelc";
    return e && e[0] ? e : d.c_str();
#else
    return e;
#endif
}

// A binary PPM (P6, maxval 255) -> Px8 pixels. False when the file is not one.
bool ReadPpm(const std::string& path, int* w, int* h, std::vector<Px8>* out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    int maxv = 0;
    char magic[3] = {0, 0, 0};
    bool ok = std::fscanf(f, "%2s %d %d %d", magic, w, h, &maxv) == 4 && std::strcmp(magic, "P6") == 0 && maxv == 255 && *w > 0 && *h > 0;
    if (ok) {
        std::fgetc(f);  // the single whitespace after the header
        std::vector<std::uint8_t> rgb((size_t)*w * *h * 3);
        ok = std::fread(rgb.data(), 1, rgb.size(), f) == rgb.size();
        if (ok) {
            out->resize((size_t)*w * *h);
            for (size_t i = 0; i < out->size(); ++i) {
                Px8 p;
                p.alpha = 255;
                p.red = rgb[3 * i];
                p.green = rgb[3 * i + 1];
                p.blue = rgb[3 * i + 2];
                (*out)[i] = p;
            }
        }
    }
    std::fclose(f);
    return ok;
}

void WritePgm(const std::string& path, const std::vector<float>& v, int w, int h) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P5\n%d %d\n255\n", w, h);
    std::vector<std::uint8_t> b(v.size());
    for (size_t i = 0; i < v.size(); ++i) b[i] = (std::uint8_t)(std::min(1.f, std::max(0.f, v[i])) * 255.f + 0.5f);
    std::fwrite(b.data(), 1, b.size(), f);
    std::fclose(f);
}

// Real footage: consecutive frames as PPM files (made with ffmpeg from a copy of the clip; the clip itself is never touched).
// No ground truth here, so three things are reported: the frame-to-frame change of the exported map (flicker: the true depth
// of a slow shot changes little between consecutive frames, so most of the change is the estimator's own instability), how
// far each map differs from the stretched one in the 4% band along the picture's edges (where the bars of the fitted
// layout touch the picture: a rim there is an artifact of the bars) and the maps themselves, written as
// <out>/<variant>.pgm (near = white) for a look.
struct Variant2 {
    std::string name;
    const DepthBackend* be;
};

double BandDiff(const std::vector<float>& a, const std::vector<float>& b, int W, int H, int side) {
    // side 0 left, 1 right, 2 top, 3 bottom: mean |a - b| over the 4% band
    const int bw = std::max(1, W / 25), bh = std::max(1, H / 25);
    double sum = 0;
    long n = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const bool in = side == 0 ? x < bw : side == 1 ? x >= W - bw : side == 2 ? y < bh : y >= H - bh;
            if (!in) continue;
            sum += std::fabs(a[(size_t)y * W + x] - b[(size_t)y * W + x]);
            ++n;
        }
    return n ? sum / (double)n : 0.0;
}

int RealFootage(const std::string& out_dir, const std::vector<std::string>& files, const std::vector<Variant2>& vars) {
    Clip c;
    for (const std::string& f : files) {
        int w, h;
        std::vector<Px8> px;
        if (!ReadPpm(f, &w, &h, &px)) {
            std::printf("cannot read %s (a binary PPM, maxval 255)\n", f.c_str());
            return 1;
        }
        if (c.px.empty()) {
            c.W = w;
            c.H = h;
        } else if (w != c.W || h != c.H) {
            std::printf("%s is %d x %d, the first frame is %d x %d\n", f.c_str(), w, h, c.W, c.H);
            return 1;
        }
        c.px.push_back(std::move(px));
    }
    const int n = (int)c.px.size();
    if (n < 5) {
        std::printf("real needs at least 5 frames (the estimate looks 2 either side)\n");
        return 1;
    }
    std::printf("%d frames of %d x %d\n", n, c.W, c.H);
    const size_t nv = vars.size();
    std::vector<std::vector<float>> prev(nv), prev0(nv), mid(nv);
    std::vector<double> sum(nv, 0.0), sum0(nv, 0.0);
    int cnt = 0;
    const int midk = 2 + (n - 4) / 2;
    for (int k = 2; k + 2 < n; ++k) {
        for (size_t v = 0; v < nv; ++v) {
            double ms;
            std::vector<float> o = Estimate(c, k, 2, vars[v].be, &ms);
            std::vector<float> o0 = Estimate(c, k, 0, vars[v].be);  // no temporal window: each frame on its own
            if (!prev[v].empty()) {
                sum[v] += MeanAbsDiff(o, prev[v]);
                sum0[v] += MeanAbsDiff(o0, prev0[v]);
                if (v == 0) ++cnt;
            }
            if (k == midk) mid[v] = o;
            prev[v] = std::move(o);
            prev0[v] = std::move(o0);
        }
    }
    std::printf("frame-to-frame change of the exported map over %d steps (window 5 | no window):\n", cnt);
    for (size_t v = 0; v < nv; ++v) std::printf("  %-28s %.4f | %.4f\n", vars[v].name.c_str(), sum[v] / cnt, sum0[v] / cnt);
    std::printf("rank correlation of the middle frame's map with the first variant's:");
    for (size_t v = 1; v < nv; ++v) std::printf("  %s %.3f", vars[v].name.c_str(), depthscene::Spearman(mid[0], mid[v]));
    std::printf("\n");
    // The variant named "stretch" (if any) has no bars: the reference for the edge bands.
    size_t ref = nv;
    for (size_t v = 0; v < nv; ++v)
        if (vars[v].name.find("stretch") != std::string::npos) ref = v;
    if (ref < nv) {
        std::printf("mean |difference to the stretched map| in the 4%% band along the edge (left right top bottom), and over the whole picture:\n");
        for (size_t v = 0; v < nv; ++v) {
            if (v == ref || vars[v].name == "classic") continue;
            std::printf("  %-28s %.4f %.4f %.4f %.4f | all %.4f\n", vars[v].name.c_str(), BandDiff(mid[v], mid[ref], c.W, c.H, 0),
                        BandDiff(mid[v], mid[ref], c.W, c.H, 1), BandDiff(mid[v], mid[ref], c.W, c.H, 2),
                        BandDiff(mid[v], mid[ref], c.W, c.H, 3), MeanAbsDiff(mid[v], mid[ref]));
        }
    }
    for (size_t v = 0; v < nv; ++v) {
        std::string fn = vars[v].name;
        for (char& ch : fn)
            if (ch == ' ' || ch == ',' || ch == '(' || ch == ')') ch = '_';
        WritePgm(out_dir + "/" + fn + ".pgm", mid[v], c.W, c.H);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "all";
    auto net = aegl::MakeCoreMlDepthNet(Dir());
    if (!net) {
        std::printf("no Core ML backend in this build\n");
        return 0;
    }
    const double tl0 = NowMs();
    if (!net->Ready()) {
        std::printf("model not available (%s): %s\n", Dir(), net->Status());
        return 0;
    }
    std::printf("model loaded in %.0f ms (%s)\n\n", NowMs() - tl0, Dir());

    auto classical = MakeClassicalDepthBackend();
    if (what == "real") {
        if (argc < 8) {
            std::printf("usage: bench_depth_ai real <out-dir> <frame0.ppm> ... (at least 5 frames)\n");
            return 1;
        }
        NeuralOptions o_rep, o_mir, o_str, o_auto;
        o_auto.aspect = kNetFitAuto;
        o_rep.aspect = kNetFit;
        o_mir.aspect = kNetFitMirror;
        o_str.aspect = kNetStretch;
        const NeuralDepthBackend b_rep(net.get(), o_rep), b_mir(net.get(), o_mir), b_str(net.get(), o_str), b_auto(net.get(), o_auto);
        std::vector<std::string> files;
        for (int i = 3; i < argc; ++i) files.push_back(argv[i]);
        return RealFootage(argv[2], files,
                           {{"classic", classical.get()}, {"ai_fit_repeat", &b_rep}, {"ai_fit_mirror", &b_mir}, {"ai_stretch", &b_str}, {"ai_fit_auto", &b_auto}});
    }
    struct Cfg {
        std::string name;
        NeuralOptions o;
    };
    std::vector<Cfg> cfgs;
    auto add = [&](const char* n, int aspect, int per_frame, float lo, float hi) {
        NeuralOptions o;
        o.aspect = aspect;
        o.per_frame = per_frame;
        o.lo_pct = lo;
        o.hi_pct = hi;
        cfgs.push_back({n, o});
    };
    add("fit    per-frame p1..p99", kNetFit, 1, 0.01f, 0.99f);
    add("mirror per-frame p1..p99", kNetFitMirror, 1, 0.01f, 0.99f);
    add("auto   per-frame p1..p99", kNetFitAuto, 1, 0.01f, 0.99f);
    add("stretch per-frame p1..p99", kNetStretch, 1, 0.01f, 0.99f);
    add("fit    stabilized p1..p99", kNetFit, 0, 0.01f, 0.99f);
    add("stretch stabilized p1..p99", kNetStretch, 0, 0.01f, 0.99f);
    add("fit    per-frame p0..p100", kNetFit, 1, 0.f, 1.f);
    add("fit    per-frame p5..p95", kNetFit, 1, 0.05f, 0.95f);
    std::vector<NeuralDepthBackend> bes;
    for (const Cfg& c : cfgs) bes.emplace_back(net.get(), c.o);

    // ---------------------------------------------------------------- rank correlation
    if (what == "all" || what == "aspect") {
        struct Sc {
            const char* name;
            Clip clip;
            int cur, radius;
        };
        std::vector<Sc> scs;
        scs.push_back({"480x270 single frame", MakeClip(depthscene::DefaultSpec(480, 270), 1, 0.f, 0.01f, 0.f), 0, 0});
        scs.push_back({"480x270 moving 0.12 m/frame, window 5", MakeClip(depthscene::DefaultSpec(480, 270), 7, 0.12f, 0.01f, 0.f), 3, 2});
        scs.push_back({"480x270 static noisy 0.02, window 5", MakeClip(depthscene::DefaultSpec(480, 270), 7, 0.f, 0.02f, 0.03f), 3, 2});
        scs.push_back({"480x270 upside down, single frame", MakeClip(depthscene::DefaultSpec(480, 270), 1, 0.f, 0.01f, 0.f, true), 0, 0});
        scs.push_back({"480x270 sensor noise 0.06, single frame", MakeClip(depthscene::DefaultSpec(480, 270), 1, 0.f, 0.06f, 0.f), 0, 0});
        scs.push_back({"480x270 low light (gain 0.15), single frame", MakeClip(depthscene::DefaultSpec(480, 270), 1, 0.f, 0.01f, 0.f, false, 0.15f), 0, 0});
        scs.push_back({"1920x1080 sensor noise 0.06, single frame", MakeClip(depthscene::DefaultSpec(1920, 1080), 1, 0.f, 0.06f, 0.f), 0, 0});
        scs.push_back({"1920x1080 single frame", MakeClip(depthscene::DefaultSpec(1920, 1080), 1, 0.f, 0.01f, 0.f), 0, 0});
        {
            // a 4:3 and a 9:16 scene: the aspect handling's reason to exist
            depthscene::Spec s43 = depthscene::DefaultSpec(480, 360);
            scs.push_back({"480x360 (4:3) single frame", MakeClip(s43, 1, 0.f, 0.01f, 0.f), 0, 0});
            depthscene::Spec s916 = depthscene::DefaultSpec(270, 480);
            scs.push_back({"270x480 (9:16) single frame", MakeClip(s916, 1, 0.f, 0.01f, 0.f), 0, 0});
        }
        std::printf("Spearman vs ground truth 1/Z, all pixels / non-sky\n");
        std::printf("%-44s", "scene");
        std::printf(" %-15s", "classical");
        for (const Cfg& c : cfgs) std::printf(" %-15s", c.name.c_str());
        std::printf(" %-15s\n", "tiles");
        for (Sc& s : scs) {
            std::printf("%-44s", s.name);
            double a, n;
            Score(Estimate(s.clip, s.cur, s.radius, classical.get()), s.clip.truth[(size_t)s.cur], &a, &n);
            std::printf(" %5.3f / %5.3f  ", a, n);
            for (const NeuralDepthBackend& b : bes) {
                Score(Estimate(s.clip, s.cur, s.radius, &b), s.clip.truth[(size_t)s.cur], &a, &n);
                std::printf(" %5.3f / %5.3f  ", a, n);
            }
            {
                TileBackend tb(net.get());
                Score(Estimate(s.clip, s.cur, s.radius, &tb), s.clip.truth[(size_t)s.cur], &a, &n);
                std::printf(" %5.3f / %5.3f  ", a, n);
            }
            std::printf("\n");
        }
        std::printf("  (last column: two overlapping square tiles of the centre frame, aligned on the overlap; 16:9 and wider only)\n\n");
    }

    // ---------------------------------------------------------------- stability
    if (what == "all" || what == "stability") {
        std::printf("frame-to-frame change of the exported map (mean |d| of consecutive frames; 1 level of 255 = 0.0039)\n");
        struct St {
            const char* name;
            Clip clip;
        };
        std::vector<St> sts;
        sts.push_back({"static camera, noise 0.02, +-3% flicker", MakeClip(depthscene::DefaultSpec(480, 270), 12, 0.f, 0.02f, 0.03f)});
        sts.push_back({"camera 0.1 m/frame, noise 0.02, +-3% flicker", MakeClip(depthscene::DefaultSpec(480, 270), 12, 0.1f, 0.02f, 0.03f)});
        std::printf("%-46s", "clip");
        std::printf(" %-12s", "classical");
        for (const Cfg& c : cfgs) std::printf(" %-12s", c.name.substr(0, 11).c_str());
        std::printf("\n");
        for (St& s : sts) {
            std::printf("%-46s", s.name);
            auto run = [&](const DepthBackend* be) {
                std::vector<float> prev;
                double sum = 0, acc = 0;
                int cnt = 0;
                for (int k = 2; k <= 9; ++k) {
                    std::vector<float> o = Estimate(s.clip, k, 2, be);
                    if (!prev.empty()) {
                        sum += MeanAbsDiff(o, prev);
                        ++cnt;
                    }
                    double a, n;
                    Score(o, s.clip.truth[(size_t)k], &a, &n);
                    acc += n;
                    prev = std::move(o);
                }
                std::printf(" %.4f/%.3f ", sum / cnt, acc / 8.0);
            };
            run(classical.get());
            for (const NeuralDepthBackend& b : bes) run(&b);
            std::printf("\n");
        }
        std::printf("  (each cell: mean frame-to-frame change / mean non-sky Spearman over 8 frames)\n");
        // What the TRUE depth does between the same frames (the camera really moves): 1 / Z robustly normalized like the estimates.
        for (St& s : sts) {
            double sum = 0;
            std::vector<float> prev;
            int cnt = 0;
            for (int k = 2; k <= 9; ++k) {
                std::vector<float> g(s.clip.truth[(size_t)k].z.size());
                for (size_t i = 0; i < g.size(); ++i) g[i] = 1.f / s.clip.truth[(size_t)k].z[i];
                const NetRange r = NetRangeOf(g.data(), nullptr, g.size(), 0.01f, 0.99f);
                for (float& v : g) v = NetNormalize(v, r);
                if (!prev.empty()) {
                    sum += MeanAbsDiff(g, prev);
                    ++cnt;
                }
                prev = std::move(g);
            }
            std::printf("  ground truth (1/Z, p1..p99) changes by %.4f a frame: %s\n", sum / cnt, s.name);
        }
        // The window: Temporal Frames 0..3 for the neural backend (default configuration) and the classical one.
        std::printf("\nwindow radius sweep (frame-to-frame change / non-sky Spearman), per-frame neural | classical\n");
        for (St& s : sts) {
            std::printf("%-46s", s.name);
            for (int rad = 0; rad <= 3; ++rad) {
                for (int which = 0; which < 2; ++which) {
                    const DepthBackend* be = which == 0 ? (const DepthBackend*)&bes[2] : classical.get();
                    std::vector<float> prev;
                    double sum = 0, acc = 0;
                    int cnt = 0;
                    for (int k = 3; k <= 8; ++k) {
                        std::vector<float> o = Estimate(s.clip, k, rad, be);
                        if (!prev.empty()) {
                            sum += MeanAbsDiff(o, prev);
                            ++cnt;
                        }
                        double a, n;
                        Score(o, s.clip.truth[(size_t)k], &a, &n);
                        acc += n;
                        prev = std::move(o);
                    }
                    std::printf(" r%d %s %.4f/%.3f", rad, which == 0 ? "nn" : "cl", sum / cnt, acc / 6.0);
                }
            }
            std::printf("\n");
        }
        std::printf("\n");
    }

    // ---------------------------------------------------------------- speed
    if (what == "all" || what == "speed") {
        Clip c = MakeClip(depthscene::DefaultSpec(1920, 1080), 8, 0.1f, 0.01f, 0.f);
        std::printf("1920x1080 CPU path (stages 1-2 + backend + 7-8), window of 5, ms per frame\n");
        double ms;
        Estimate(c, 3, 2, classical.get(), &ms);
        std::printf("  classical                         %7.1f ms\n", ms);
        for (size_t i = 0; i < bes.size(); ++i) {
            // first call of a frame (cache miss: predicts) and a repeat (cache hit)
            net = aegl::MakeCoreMlDepthNet(Dir());  // a fresh engine: empty cache
            NeuralDepthBackend b(net.get(), cfgs[i].o);
            const double t0 = NowMs();
            net->Ready();
            const double load = NowMs() - t0;
            Estimate(c, 3, 2, &b, &ms);
            const double cold = ms;
            Estimate(c, 3, 2, &b, &ms);
            const double hit = ms;
            Estimate(c, 4, 2, &b, &ms);  // the next frame: 4 of its 5 window frames are remembered
            const double next = ms;
            const aegl::DepthAiStats st = aegl::DepthAiStatsOf(net.get());
            std::printf("  %-26s cold %7.1f ms (model load %6.1f)  repeat %7.1f ms  next frame %7.1f ms  (%llu predictions, %llu hits, last %.1f ms)\n",
                        cfgs[i].name.c_str(), cold, load, hit, next, st.predictions, st.cache_hits, st.last_ms);
        }
    }
    return 0;
}
