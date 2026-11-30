// Stabilize analysis bench (not a ctest: it takes a minute): Analyzed against Live on synthetic shaky footage, and the
// calibration of the analysis' match gate. Build target `stab_analysis_bench`.
//
//   stab_analysis_bench                 the table: 22 scenes, 400 frames of 320 x 180, AR(1) shake of 2 px rms
//   stab_analysis_bench N [frames]      scene N only (1-based), optionally with that many frames
//   stab_analysis_bench N [frames] s1   ... with the one-frame hop chain only (the first prototype's measurements)
//   stab_analysis_bench N [frames] s4   ... with strides 1 2 4 8 (s8 = 1..8, the default)
//   stab_analysis_bench hist            how often a match within half a pixel of the truth is found, by the two numbers
//                                       the gate looks at (StabInfo::z and ::basin), over a sweep of contrast / noise / scale
//
// "path error" is what the stabilizer's correction (the weighted mean of the neighbours' displacements, Smoothing 4,
// centered) is off by against the same mean of the true shake, rms over the frames; "do nothing" is the size of the
// correction itself (the error of not stabilizing at all). Each scene's textured frames are exact (the analytic
// texture sampled at the shaken position), then contrast-scaled and given Gaussian-ish noise.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

#include "mrd/stabanalyze.h"
#include "mrd/stabcache.h"
#include "mrd/stabilize.h"

namespace {

using namespace mrd;

float Hash(int x, int y, int s) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFF) / 16777215.f;
}
float ValueNoise(float x, float y, int s) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = (int)fx, iy = (int)fy;
    float u = x - fx, v = y - fy;
    u = u * u * (3.f - 2.f * u);
    v = v * v * (3.f - 2.f * v);
    const float a = Hash(ix, iy, s), b = Hash(ix + 1, iy, s), c = Hash(ix, iy + 1, s), d = Hash(ix + 1, iy + 1, s);
    const float top = a + (b - a) * u, bot = c + (d - c) * u;
    return top + (bot - top) * v;
}
float Texture(float x, float y, float scale) {
    x /= scale;
    y /= scale;
    return 0.15f + 0.45f * ValueNoise(x / 3.7f, y / 3.7f, 1) + 0.3f * ValueNoise(x / 9.3f, y / 9.3f, 2) +
           0.2f * ValueNoise(x / 21.f, y / 21.f, 3);
}

struct Scene {
    const char* name;
    int W = 320, H = 180, N = 400;
    float contrast = 1.f, noise8 = 0.f, texscale = 1.f;
    double sigma = 2.0, phi = 0.9, pan = 0.0, roll = 0.0;
    int motion = 1, subpixel = 1, r = 16;
    float box = 0.f;     // a textured box moving across the picture (half size / picture size)
    bool cut = false;    // frames 150..164 black
};

// The luma plane of one frame (the texture at c + s R (p - c) + t, as the engine reads it).
std::vector<uint8_t> Frame(const Scene& sc, double tx, double ty, double th, uint32_t seed, double box_x) {
    std::vector<uint8_t> q((size_t)sc.W * sc.H);
    const float cx = sc.W * 0.5f, cy = sc.H * 0.5f, ca = (float)std::cos(th), sa = (float)std::sin(th);
    for (int y = 0; y < sc.H; ++y)
        for (int x = 0; x < sc.W; ++x) {
            const float ux = x + 0.5f - cx - (float)tx, uy = y + 0.5f - cy - (float)ty;
            float v = 0.5f + (Texture(cx + ca * ux + sa * uy, cy - sa * ux + ca * uy, sc.texscale) - 0.5f) * sc.contrast;
            if (sc.box > 0.f) {
                const float bx = x + 0.5f - cx - (float)box_x, by = y + 0.5f - cy;
                if (std::fabs(bx) < sc.box * sc.W && std::fabs(by) < sc.box * sc.H)
                    v = 0.5f + (Texture(bx * 1.3f + 500.f, by * 1.3f - 300.f, 1.f) - 0.5f) * sc.contrast;
            }
            if (sc.noise8 > 0.f) {
                float g = 0.f;
                for (int k = 0; k < 4; ++k) g += Hash(x, y, (int)(seed * 8u + (uint32_t)k + 11u)) - 0.5f;
                v += g * (sc.noise8 / 255.f) * 1.7320508f;
            }
            const float lum = 0.2126f * v + 0.7152f * (v * 0.9f) + 0.0722f * (1.f - 0.5f * v);
            q[(size_t)y * sc.W + x] = (uint8_t)((lum < 0.f ? 0.f : (lum > 1.f ? 1.f : lum)) * 255.f + 0.5f);
        }
    return q;
}

void Run(const Scene& sc, const std::string& mode) {
    std::mt19937 rng(12345);
    std::normal_distribution<double> gauss(0.0, 1.0);
    const int N = sc.N;
    std::vector<double> sx((size_t)N), sy((size_t)N), th((size_t)N);
    double x = 0, y = 0, t = 0;
    const double innov = std::sqrt(1.0 - sc.phi * sc.phi);
    for (int i = 0; i < N; ++i) {
        x = sc.phi * x + sc.sigma * innov * gauss(rng);
        y = sc.phi * y + sc.sigma * innov * gauss(rng);
        t = sc.phi * t + sc.roll * innov * gauss(rng);
        sx[(size_t)i] = x + sc.pan * i;
        sy[(size_t)i] = y;
        th[(size_t)i] = t;
    }
    std::vector<std::vector<uint8_t>> planes;
    for (int i = 0; i < N; ++i)
        planes.push_back(sc.cut && i >= 150 && i < 165 ? std::vector<uint8_t>((size_t)sc.W * sc.H, 0)
                                                        : Frame(sc, sx[(size_t)i], sy[(size_t)i], th[(size_t)i], (uint32_t)i, 0.7 * i - 140));

    StabAnalyzerConfig cfg;
    cfg.lw = sc.W;
    cfg.lh = sc.H;
    cfg.search_range = sc.r;
    cfg.subpixel = sc.subpixel;
    cfg.motion = sc.motion;
    if (mode == "s1") {
        cfg.n_strides = 1;
    } else if (mode == "s4") {
        cfg.n_strides = 4;
        const int v[4] = {1, 2, 4, 8};
        for (int k = 0; k < 4; ++k) cfg.strides[k] = v[k];
    }
    StabAnalyzer an(cfg);
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < N; ++i) {
        const ConstView<PxQ> v{reinterpret_cast<const PxQ*>(planes[(size_t)i].data()), sc.W, sc.H, sc.W};
        uint8_t sig[kStabSigBytes];
        StabSigCompute(v, sc.W, sc.H, 0, 0, sig);
        an.Add(planes[(size_t)i].data(), sc.W, sig);
    }
    StabCache cache;
    StabAnalysisStats stats;
    an.Finish(&cache, &stats);
    const auto t1 = std::chrono::steady_clock::now();
    cache.layer_w = sc.W;
    cache.layer_h = sc.H;
    std::vector<uint8_t> blob;
    StabCacheSerialize(cache, &blob);
    StabCacheView view;
    StabCacheOpen(blob.data(), blob.size(), true, &view);

    const int K = 4;
    int off[16], n = 0;
    for (int k = -K; k <= K; ++k)
        if (k != 0) off[n++] = k;
    double e_live = 0, e_an = 0, e_zero = 0, pose2 = 0;
    int cnt = 0;
    for (int f = 0; f < N; ++f) {
        StabArgs a;
        a.lw = sc.W;
        a.lh = sc.H;
        a.r = sc.r;
        a.subpixel = sc.subpixel;
        a.motion = sc.motion;
        a.n = n;
        double sw = 1.0, tx = 0, ty = 0;
        for (int k = 0; k < n; ++k) {
            const int g = f + off[k];
            a.w[k] = (g >= 0 && g < N) ? (float)(K + 1 - std::abs(off[k])) / (float)(K + 1) : 0.f;
            if (a.w[k] == 0.f) continue;
            tx += a.w[k] * (sx[(size_t)g] - sx[(size_t)f]);
            ty += a.w[k] * (sy[(size_t)g] - sy[(size_t)f]);
            sw += a.w[k];
        }
        tx /= sw;
        ty /= sw;
        StabMotion mo[16];
        const ConstView<PxQ> cur{reinterpret_cast<const PxQ*>(planes[(size_t)f].data()), sc.W, sc.H, sc.W};
        for (int k = 0; k < n; ++k) {
            if (a.w[k] == 0.f) continue;
            const ConstView<PxQ> fr{reinterpret_cast<const PxQ*>(planes[(size_t)(f + off[k])].data()), sc.W, sc.H, sc.W};
            mo[k] = StabMeasure(cur, fr, a, 0, 0, 0, 0);
        }
        float lmx, lmy, lA, lB;
        StabPathFromMotions(mo, a, &lmx, &lmy, &lA, &lB);
        StabPathQuery q;
        q.frame = f;
        q.off = off;
        q.ds = 1.f;
        q.total_frames = N;
        float amx, amy, aA, aB;
        uint8_t sg[kStabSigBytes];
        if (!StabAnalyzedPath(view, q, a, &amx, &amy, &aA, &aB, sg)) continue;
        e_live += std::pow(lmx - tx, 2) + std::pow(lmy - ty, 2);
        e_an += std::pow(amx - tx, 2) + std::pow(amy - ty, 2);
        e_zero += tx * tx + ty * ty;
        StabCacheFrame cf;
        view.Get(f, &cf);
        pose2 += std::pow(cf.ex - (sx[(size_t)f] - sx[0]), 2) + std::pow(cf.ey - (sy[(size_t)f] - sy[0]), 2);
        ++cnt;
    }
    cnt = std::max(cnt, 1);
    std::printf("%-26s Live %.3f | Analyzed %.3f | do nothing %.3f | pose drift rms %.2f | weak %3d | %4.1f ms/frame | %zu B\n", sc.name,
                std::sqrt(e_live / cnt), std::sqrt(e_an / cnt), std::sqrt(e_zero / cnt), std::sqrt(pose2 / cnt), stats.weak,
                std::chrono::duration<double, std::milli>(t1 - t0).count() / N, blob.size());
    std::fflush(stdout);
}

// How often the integer search finds the truth (within half a pixel), by the match's z and basin numbers.
void Histogram() {
    const int NB = 6, NZ = 5;
    const double bedge[NB + 1] = {0, .15, .3, .45, .6, .8, 9};
    const double zedge[NZ + 1] = {0, 3.5, 4.5, 6, 9, 1e9};
    long cnt[NB][NZ] = {}, ok[NB][NZ] = {};
    for (float tsc : {1.f, 3.f, 8.f})
        for (float c : {1.f, .5f, .3f, .2f, .15f, .12f, .1f, .08f, .05f})
            for (float nz : {0.f, 3.f, 6.f, 10.f}) {
                Scene sc{"hist"};
                sc.texscale = tsc;
                sc.contrast = c;
                sc.noise8 = nz;
                const int N = 24;
                std::mt19937 rng(77);
                std::normal_distribution<double> gauss(0.0, 1.0);
                std::vector<double> tx((size_t)N), ty((size_t)N);
                double x = 0, y = 0;
                for (int i = 0; i < N; ++i) {
                    x = 0.9 * x + 0.87 * gauss(rng);
                    y = 0.9 * y + 0.87 * gauss(rng);
                    tx[(size_t)i] = x;
                    ty[(size_t)i] = y;
                }
                std::vector<std::vector<uint8_t>> pl;
                for (int i = 0; i < N; ++i) pl.push_back(Frame(sc, tx[(size_t)i], ty[(size_t)i], 0, (uint32_t)i, 0));
                for (int g = 1; g < N; ++g)
                    for (int stride : {1, 4}) {
                        const int f = g - stride;
                        if (f < 0) continue;
                        StabArgs a;
                        a.lw = sc.W;
                        a.lh = sc.H;
                        a.r = 16;
                        StabInfo info;
                        const StabMotion m = StabMeasure(ConstView<PxQ>{reinterpret_cast<const PxQ*>(pl[(size_t)f].data()), sc.W, sc.H, sc.W},
                                                         ConstView<PxQ>{reinterpret_cast<const PxQ*>(pl[(size_t)g].data()), sc.W, sc.H, sc.W}, a,
                                                         0, 0, 0, 0, &info);
                        const double err = std::hypot(m.dx - (tx[(size_t)g] - tx[(size_t)f]), m.dy - (ty[(size_t)g] - ty[(size_t)f]));
                        int bi = 0, zi = 0;
                        while (bi < NB - 1 && info.basin >= bedge[bi + 1]) ++bi;
                        while (zi < NZ - 1 && info.z >= zedge[zi + 1]) ++zi;
                        ++cnt[bi][zi];
                        if (err < 0.5) ++ok[bi][zi];
                    }
            }
    std::printf("matches within 0.5 px of the truth, by basin (rows) and z (columns <3.5, 3.5-4.5, 4.5-6, 6-9, 9+): %% (count)\n");
    for (int b = 0; b < NB; ++b) {
        std::printf("basin %.2f-%.2f:", bedge[b], bedge[b + 1]);
        for (int z = 0; z < NZ; ++z) {
            if (cnt[b][z]) std::printf("  %3.0f%% (%4ld)", 100.0 * (double)ok[b][z] / (double)cnt[b][z], cnt[b][z]);
            else std::printf("      -      ");
        }
        std::printf("\n");
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "hist") {
        Histogram();
        return 0;
    }
    std::vector<Scene> S;
    auto add = [&](const char* name, auto fn) {
        Scene s{name};
        fn(s);
        S.push_back(s);
    };
    add("clean", [](Scene&) {});
    add("noise 3", [](Scene& s) { s.noise8 = 3; });
    add("noise 8", [](Scene& s) { s.noise8 = 8; });
    add("contrast .3 noise 3", [](Scene& s) { s.contrast = .3f; s.noise8 = 3; });
    add("contrast .15 noise 4", [](Scene& s) { s.contrast = .15f; s.noise8 = 4; });
    add("contrast .13 noise 4", [](Scene& s) { s.contrast = .13f; s.noise8 = 4; });
    add("contrast .12 noise 5", [](Scene& s) { s.contrast = .12f; s.noise8 = 5; });
    add("contrast .1 noise 6", [](Scene& s) { s.contrast = .1f; s.noise8 = 6; });
    add("contrast .06 noise 6", [](Scene& s) { s.contrast = .06f; s.noise8 = 6; });
    add("contrast .1 noise 12", [](Scene& s) { s.contrast = .1f; s.noise8 = 12; });
    add("noise only (no texture)", [](Scene& s) { s.contrast = 0.f; s.noise8 = 8; });
    add("smooth x4 clean", [](Scene& s) { s.texscale = 4.f; });
    add("smooth x4 c.3 noise 4", [](Scene& s) { s.texscale = 4.f; s.contrast = .3f; s.noise8 = 4; });
    add("smooth x8 c.2 noise 3", [](Scene& s) { s.texscale = 8.f; s.contrast = .2f; s.noise8 = 3; });
    add("smooth x8 c.1 noise 3", [](Scene& s) { s.texscale = 8.f; s.contrast = .1f; s.noise8 = 3; });
    add("pan 1.5 px/frame noise 3", [](Scene& s) { s.pan = 1.5; s.noise8 = 3; });
    add("moving box noise 3", [](Scene& s) { s.box = 0.18f; s.noise8 = 3; });
    add("black stretch (15 fr)", [](Scene& s) { s.cut = true; s.noise8 = 2; });
    add("subpixel off noise 3", [](Scene& s) { s.subpixel = 0; s.noise8 = 3; });
    add("rotation&scale roll .01", [](Scene& s) { s.motion = 2; s.roll = 0.01; s.noise8 = 3; });
    add("rotation&scale roll .03", [](Scene& s) { s.motion = 2; s.roll = 0.03; s.noise8 = 3; });
    add("search range 32, noise 3", [](Scene& s) { s.r = 32; s.sigma = 6.0; s.noise8 = 3; });
    const int which = argc > 1 ? std::atoi(argv[1]) : 0;
    const int frames = argc > 2 ? std::atoi(argv[2]) : 0;
    const std::string mode = argc > 3 ? argv[3] : "";
    for (size_t i = 0; i < S.size(); ++i) {
        if (which > 0 && (int)i + 1 != which) continue;
        if (frames > 0) S[i].N = frames;
        Run(S[i], mode);
    }
    return 0;
}
