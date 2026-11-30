// fxtest — generic end-to-end test for ONE Meridian plugin on the mock host
// (Linux verification rig). Compiled once per effect with that effect's
// objects + generated gendir on the include path (tests/CMakeLists.txt).
//
// For the defaults and a seeded sweep of random parameter sets (the popup /
// checkbox / slider / angle / point / color space, and B connected or not for
// transitions) it checks, through the effect's real EffectMain:
//   rects    result ⊆ request, max ⊇ result, GPU/CPU agree on rects
//   written  no NaN / unwritten pixel (outputs are pre-filled with sentinels)
//   gpu      OpenCL render (same kernels, real gpu.cpp dispatch) vs CPU 32f
//            (absolute gpu_eps, + gpu_rel x |value| for unbounded HDR output)
//   roi      sub-rect renders equal the matching crop of the full render
//   depth    8 and 16 bpc CPU paths vs the 32f path on identical input
//            (8-bit-exact; 16 bpc against a 32f render of its quantized input)
//   hdr      32f input outside [0,1] stays finite (CPU + GPU)
//   halfres  1/2 downsample: CPU vs GPU parity, finite output
//   cache    output varying with frame time only when GuidMixIn was called
//   ends     transitions: progress 0 / 100 are bit-exact A / B (CPU + GPU)
// Tolerances come from the manifest's optional [test] table (test_config.h).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <sys/stat.h>

#include "aegl/wipe_effect.h"
#include "mock_host.h"
#include "mrd/gradstops.h"
#include "png_write.h"
#include "rig_opencl.h"
#include "test_config.h"

#if MRD_HAS_OPENCL_SOURCE
#include "kernels_opencl.h"
const char* mrdrig::OpenCLSource() { return kMrdOpenCLSource; }
#else
const char* mrdrig::OpenCLSource() { return nullptr; }
#endif

extern "C" PF_Err EffectMain(PF_Cmd, PF_InData*, PF_OutData*, PF_ParamDef*[], PF_LayerDef*,
                             void*);

using mrdhost::Depth;
using mrdhost::Image;
using mrdhost::MockHost;
using mrdhost::RenderResult;
using mrdhost::RenderSpec;

namespace {

int g_checks = 0, g_fail = 0;

void Fail(const char* fmt, const std::string& ctx, double a = 0, double b = 0) {
    ++g_fail;
    if (g_fail <= 40) {
        std::printf("  FAIL [%s] ", ctx.c_str());
        std::printf(fmt, a, b);
        std::printf("\n");
    }
}

bool Check(bool ok, const char* what, const std::string& ctx, double a = 0, double b = 0) {
    ++g_checks;
    if (!ok) Fail(what, ctx, a, b);
    return ok;
}

// ------------------------------------------------------------------ inputs

uint32_t Hash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed * 2654435761u + 12345u) {}
    uint32_t Next() { return s = Hash(s + 0x9e3779b9u); }
    double Uni() { return (Next() >> 8) * (1.0 / 16777216.0); }
    int Int(int n) { return (int)(Uni() * n) % (n > 0 ? n : 1); }
};

float Q8(float v) {  // 8-bit representable, so the 8 bpc and 32f renders see identical input
    v = v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
    return std::round(v * 255.f) / 255.f;
}

// The image as a 16 bpc world holds it (n / 32768, as the mock host stores
// it; k / 255 is not representable): the 16 bpc depth check's 32f reference
// renders this, so both see identical input.
Image Q16(const Image& src) {
    Image o = src;
    for (float& v : o.px) v = (float)std::lround((v < 0.f ? 0.f : (v > 1.f ? 1.f : v)) * 32768.f) / 32768.f;
    return o;
}

// Smooth ramps + hard edges + fine detail + an alpha ramp and a transparent
// corner: exercises filters, thresholds, alpha handling and bounds.
Image MakeLayer(int w, int h, int variant, bool hdr) {
    Image img(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float u = (x + 0.5f) / w, v = (y + 0.5f) / h;
            float r, g, b, a;
            if (variant == 0) {
                r = u;
                g = 0.5f + 0.45f * std::sin(6.2831853f * (u * 2.f + v));
                b = ((x / 6 + y / 5) & 1) ? 0.85f : 0.15f;
                if (x > w / 2 && x < w / 2 + 9 && y > h / 3 && y < h - 6) r = g = b = 1.f;
                a = 1.f;
                if (y > (3 * h) / 4) a = 1.f - (float)(y - (3 * h) / 4) / (h / 4 + 1);
                if (x < w / 6 && y < h / 5) a = 0.f;
            } else if (variant >= 2) {
                // Depth-map-like: a smooth field with a nearer disc / bar (opaque).
                const float du = u - (variant == 2 ? 0.4f : 0.6f), dv = v - 0.5f;
                r = variant == 2 ? 0.25f + 0.6f * u : 0.85f - 0.6f * v;
                if (variant == 2 && du * du + dv * dv < 0.04f) r = 0.1f;
                if (variant == 3 && u > 0.55f && u < 0.7f) r = 0.2f;
                g = b = r;
                a = 1.f;
            } else {
                r = 0.2f + 0.6f * v;
                g = ((x * 7 + y * 3) % 11) / 10.f;
                b = 1.f - u;
                a = (x + y) % 17 == 0 ? 0.5f : 1.f;
                if (x > (3 * w) / 4 && y < h / 4) a = 0.f;
            }
            if (hdr) {
                r = r * 4.f - 0.5f;
                g = g * 3.f;
                b = b * 2.5f - 0.25f;
            } else {
                r = Q8(r);
                g = Q8(g);
                b = Q8(b);
                a = Q8(a);
            }
            float* p = img.at(x, y);
            p[0] = r;
            p[1] = g;
            p[2] = b;
            p[3] = a;
        }
    }
    return img;
}

// ------------------------------------------------------------------ compare

struct Diff {
    double max = 0.0;
    long over = 0;      // values over the tolerance
    long n = 0;
    long nonfinite = 0;
};

// Compares a and b over the intersection of their rects (layer coords), in
// PREMULTIPLIED terms (rgb*a, a): that is what compositing sees, and it keeps
// the meaningless straight color of near-transparent pixels (which 8-bit
// storage legitimately cannot hold) out of the metric.
// Values of `ref` are clamped to [0,1] first when `clamp_ref` (8/16 bpc).
// A value is over when |a - ref| > tol + rel x |ref| (premultiplied).
Diff Compare(const RenderResult& a, const RenderResult& ref, double tol, bool clamp_ref, double rel = 0.0) {
    Diff d;
    const PF_LRect& ra = a.result_rect;
    const PF_LRect& rb = ref.result_rect;
    const int x0 = ra.left > rb.left ? ra.left : rb.left;
    const int y0 = ra.top > rb.top ? ra.top : rb.top;
    const int x1 = ra.right < rb.right ? ra.right : rb.right;
    const int y1 = ra.bottom < rb.bottom ? ra.bottom : rb.bottom;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const float* p = a.img.at(x - ra.left, y - ra.top);
            const float* q = ref.img.at(x - rb.left, y - rb.top);
            double qa = q[3];
            if (clamp_ref) qa = qa < 0 ? 0 : (qa > 1 ? 1 : qa);
            for (int c = 0; c < 4; ++c) {
                double qv = q[c];
                if (clamp_ref) qv = qv < 0 ? 0 : (qv > 1 ? 1 : qv);
                double pv = p[c];
                if (c < 3) {
                    pv *= p[3];
                    qv *= qa;
                }
                ++d.n;
                if (!std::isfinite(pv) || !std::isfinite(qv)) {
                    ++d.nonfinite;
                    continue;
                }
                const double e = std::fabs(pv - qv);
                if (e > d.max) d.max = e;
                if (e > tol + rel * std::fabs(qv)) ++d.over;
            }
        }
    }
    return d;
}

long NonFinite(const Image& img) {
    long n = 0;
    for (float v : img.px)
        if (!std::isfinite(v)) ++n;
    return n;
}

bool IsEmpty(const PF_LRect& r) { return r.right <= r.left || r.bottom <= r.top; }

bool Contains(const PF_LRect& outer, const PF_LRect& inner) {
    if (IsEmpty(inner)) return true;
    return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
           inner.bottom <= outer.bottom;
}

bool OutlierOk(const Diff& d, double frac) {
    const double allowed = frac * (double)d.n;
    return d.nonfinite == 0 && (double)d.over <= (allowed < 1.0 && frac > 0 ? 1.0 : allowed);
}

// ------------------------------------------------------------------ params

// The two kinds of arbitrary-data param: the gradient-stops control draws itself in the Effect Controls window
// (PF_PUI_CONTROL); an analysis value is hidden data (PF_PUI_NO_ECW_UI, aegl/analysis.h).
bool IsStopsArb(const PF_ParamDef& p) {
    return p.param_type == PF_Param_ARBITRARY_DATA && (p.ui_flags & PF_PUI_CONTROL) != 0;
}
bool IsAnalysisArb(const PF_ParamDef& p) {
    return p.param_type == PF_Param_ARBITRARY_DATA && (p.ui_flags & PF_PUI_NO_ECW_UI) != 0;
}

std::string Describe(const MockHost& h) {
    std::string s;
    char buf[96];
    for (int i = 1; i < h.NumParams(); ++i) {
        const PF_ParamDef& p = h.Param(i);
        switch (p.param_type) {
            case PF_Param_FLOAT_SLIDER: std::snprintf(buf, sizeof buf, "%g", p.u.fs_d.value); break;
            case PF_Param_POPUP: std::snprintf(buf, sizeof buf, "#%d", (int)p.u.pd.value); break;
            case PF_Param_CHECKBOX: std::snprintf(buf, sizeof buf, "%s", p.u.bd.value ? "on" : "off"); break;
            case PF_Param_ANGLE: std::snprintf(buf, sizeof buf, "%gdeg", p.u.ad.value / 65536.0); break;
            case PF_Param_COLOR:
                std::snprintf(buf, sizeof buf, "rgb(%d,%d,%d)", p.u.cd.value.red,
                              p.u.cd.value.green, p.u.cd.value.blue);
                break;
            case PF_Param_POINT: std::snprintf(buf, sizeof buf, "pt"); break;
            case PF_Param_ARBITRARY_DATA: std::snprintf(buf, sizeof buf, "%s", IsStopsArb(p) ? "stops" : "analysis"); break;
            case PF_Param_BUTTON: std::snprintf(buf, sizeof buf, "btn"); break;
            default: std::snprintf(buf, sizeof buf, "layer"); break;
        }
        if (!s.empty()) s += " ";
        s += buf;
    }
    return s;
}

// A random gradient-stop set (2..16 stops, mostly opaque) as the flat bytes a
// project file would hold; the host turns it into a value through the effect's
// own UNFLATTEN handler, so the real arbitrary-data path runs in every sweep.
size_t RandomStopsFlat(Rng& rng, uint8_t* buf) {
    mrd::GradStops g;
    g.n = 2 + rng.Int(15);
    for (int i = 0; i < g.n; ++i) {
        g.s[i].pos = (float)rng.Uni();
        g.s[i].r = (float)rng.Uni();
        g.s[i].g = (float)rng.Uni();
        g.s[i].b = (float)rng.Uni();
        g.s[i].a = rng.Int(3) ? 1.f : (float)rng.Uni();
    }
    mrd::GradNormalize(g);
    return mrd::GradFlatten(g, buf, mrd::kGradFlatMaxBytes);
}

void Randomize(MockHost& h, Rng& rng, int layer_w, int layer_h) {
    for (int i = 1; i < h.NumParams(); ++i) {
        PF_ParamDef& p = h.MutableParam(i);
        switch (p.param_type) {
            case PF_Param_FLOAT_SLIDER: {
                const double lo = p.u.fs_d.slider_min, hi = p.u.fs_d.slider_max;
                double v = lo + (hi - lo) * rng.Uni();
                if (rng.Int(6) == 0) v = rng.Int(2) ? lo : hi;  // hit the ends too
                if (v < p.u.fs_d.valid_min) v = p.u.fs_d.valid_min;
                if (v > p.u.fs_d.valid_max) v = p.u.fs_d.valid_max;
                p.u.fs_d.value = v;
                break;
            }
            case PF_Param_POPUP:
                p.u.pd.value = 1 + rng.Int(p.u.pd.num_choices);
                break;
            case PF_Param_CHECKBOX:
                p.u.bd.value = rng.Int(2);
                break;
            case PF_Param_ANGLE:
                p.u.ad.value = (PF_Fixed)std::lround((rng.Uni() * 540.0 - 180.0) * 65536.0);
                break;
            case PF_Param_POINT:
                h.SetPoint(i, (rng.Uni() * 1.2 - 0.1) * layer_w, (rng.Uni() * 1.2 - 0.1) * layer_h);
                break;
            case PF_Param_COLOR:
                p.u.cd.value.red = (A_u_char)rng.Int(256);
                p.u.cd.value.green = (A_u_char)rng.Int(256);
                p.u.cd.value.blue = (A_u_char)rng.Int(256);
                break;
            case PF_Param_ARBITRARY_DATA: {
                if (!IsStopsArb(p)) break;  // an analysis value stays the empty analysis (nothing was analyzed)
                uint8_t flat[mrd::kGradFlatMaxBytes];
                const size_t n = RandomStopsFlat(rng, flat);
                PF_ArbitraryH ah = nullptr;
                if (h.ArbUnflatten(i, flat, n, &ah) == PF_Err_NONE && ah) h.SetArbitrary(i, ah);
                break;
            }
            default:
                break;
        }
    }
}

// "Calm" parameter sets for the pre-render checks: every animated or random
// look is switched off where a manifest lets it (sliders at their minimum or at
// 0, popups at the first / last item, checkboxes off / on), so a time-varying
// hook returns false — AE verifies that a GuidMixInPtr-declaring effect calls
// it in every SMART_PRE_RENDER, not only when the output varies with time.
void CalmParams(MockHost& h, int mode) {
    h.ResetParams();
    for (int i = 1; i < h.NumParams(); ++i) {
        PF_ParamDef& p = h.MutableParam(i);
        switch (p.param_type) {
            case PF_Param_FLOAT_SLIDER: {
                double v = p.u.fs_d.valid_min;
                if ((mode & 1) && 0.0 >= p.u.fs_d.valid_min && 0.0 <= p.u.fs_d.valid_max) v = 0.0;
                p.u.fs_d.value = v;
                break;
            }
            case PF_Param_POPUP:
                p.u.pd.value = (mode & 2) ? p.u.pd.num_choices : 1;
                break;
            case PF_Param_CHECKBOX:
                p.u.bd.value = (mode & 4) ? 1 : 0;
                break;
            default:
                break;
        }
    }
}

// ------------------------------------------------------------------ driver

struct Stats {
    double gpu = 0, roi = 0, d8 = 0, d16 = 0, half = 0;
    double ai_gpu = 0, ai_d8 = 0, ai_d16 = 0, ai_half = 0;  // the sets that choose the depth AI item, kept apart
    int ai_sets = 0;
    // The worst fraction of values over the tolerance in any one comparison (what depth_outlier_frac and friends bound).
    double f_gpu = 0, f_d8 = 0, f_d16 = 0, ai_f_gpu = 0, ai_f_d8 = 0, ai_f_d16 = 0;
};

void Track(double* slot, double v) {
    if (v > *slot) *slot = v;
}
void TrackFrac(double* slot, const Diff& d) { Track(slot, d.n ? (double)d.over / (double)d.n : 0.0); }

// Photo-like sample layers for visual contact sheets (--dump).
Image MakeSample(int w, int h, int variant) {
    Image img(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float u = (x + 0.5f) / w, v = (y + 0.5f) / h;
            float r, g, b, a = 1.f;
            if (variant == 0) {  // dusk sky, sun, hills, a bright window strip
                r = 0.95f - 0.55f * v;
                g = 0.55f - 0.35f * v;
                b = 0.35f + 0.45f * v;
                const float dx = u - 0.68f, dy = v - 0.38f;
                const float d = std::sqrt(dx * dx + dy * dy);
                if (d < 0.12f) r = g = b = 1.f;
                const float hill = 0.72f + 0.08f * std::sin(u * 9.f) + 0.04f * std::sin(u * 23.f);
                if (v > hill) { r = 0.08f; g = 0.12f + 0.1f * u; b = 0.1f; }
                if (u > 0.18f && u < 0.24f && v > 0.55f && v < 0.9f) { r = 1.f; g = 0.9f; b = 0.5f; }
                if (u < 0.08f) a = u / 0.08f;  // soft transparent edge on the left
            } else {  // rings + checker, cool palette
                const float dx = u - 0.4f, dy = v - 0.55f;
                const float ring = 0.5f + 0.5f * std::cos(std::sqrt(dx * dx + dy * dy) * 60.f);
                const bool chk = ((int)(u * 8) + (int)(v * 6)) & 1;
                r = chk ? 0.15f + 0.5f * ring : 0.55f;
                g = 0.25f + 0.55f * v * ring;
                b = chk ? 0.85f : 0.35f + 0.5f * ring;
            }
            float* p = img.at(x, y);
            p[0] = r; p[1] = g; p[2] = b; p[3] = a;
        }
    return img;
}

// Contact sheet: each frame composited over a checkerboard, left to right.
void AppendTile(std::vector<uint8_t>& sheet, int sheet_w, int x0, const RenderResult& r,
                const PF_LRect& frame, bool checker = true) {
    for (int y = frame.top; y < frame.bottom; ++y)
        for (int x = frame.left; x < frame.right; ++x) {
            const int sx = x0 + (x - frame.left), sy = y - frame.top;
            const float chk = !checker ? 0.f : ((((x >> 3) + (y >> 3)) & 1) ? 0.62f : 0.38f);
            float c[4] = {0, 0, 0, 0};
            if (x >= r.result_rect.left && x < r.result_rect.right && y >= r.result_rect.top &&
                y < r.result_rect.bottom) {
                const float* p = r.img.at(x - r.result_rect.left, y - r.result_rect.top);
                for (int k = 0; k < 4; ++k) c[k] = std::isfinite(p[k]) ? p[k] : 1.f;
            }
            const float al = c[3] < 0 ? 0 : (c[3] > 1 ? 1 : c[3]);
            uint8_t* q = &sheet[((size_t)sy * sheet_w + sx) * 4];
            for (int k = 0; k < 3; ++k) {
                float v = c[k] * al + chk * (1.f - al);
                v = v < 0 ? 0 : (v > 1 ? 1 : v);
                q[k] = (uint8_t)std::lround(v * 255.f);
            }
            q[3] = 255;
        }
}

// --dump <dir> [--param N=V ...] [--noisy|--banded] [--no-b]: visual contact sheet of the effect (CPU
// 32f); --no-b leaves the layer param (Layer B / Matte) disconnected.
// Transitions: progress 0/25/50/75/100 (B connected). Others: source,
// defaults, then two seeded random parameter sets.
int Dump(MockHost& h, const std::string& dir, int argc, char** argv) {
    using namespace fxtest_cfg;
    // --size W H: the layer size (default 240 x 160). --still: one render of the defaults (plus --param overrides)
    // at --frame N (default 5), written without the checkerboard margin. --black: an opaque black source layer
    // (for effects that make their own picture). A still is composited over black, not the checkerboard. For
    // documentation stills, e.g. docs/assets/hero.png (tools/brand/make_hero.py).
    int W = 240, Hh = 160, M = 16, still_frame = 5;
    bool still = false, black = false;
    for (int i = 0; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--size" && i + 2 < argc) {
            W = std::max(16, std::atoi(argv[i + 1]));
            Hh = std::max(16, std::atoi(argv[i + 2]));
        } else if (arg == "--frame" && i + 1 < argc) {
            still_frame = std::atoi(argv[i + 1]);
        } else if (arg == "--still") {
            still = true;
        } else if (arg == "--black") {
            black = true;
        }
    }
    if (still) M = 0;
    Image A = MakeSample(W, Hh, 0);
    if (black)
        for (int y = 0; y < Hh; ++y)
            for (int x = 0; x < W; ++x) {
                float* q = A.at(x, y);
                q[0] = q[1] = q[2] = 0.f;
                q[3] = 1.f;
            }
    const Image B = MakeSample(W, Hh, 1);
    const Image C0 = MakeLayer(W, Hh, 2, false), C1 = MakeLayer(W, Hh, 3, false);  // aux layers
    for (int i = 0; i < argc; ++i) {
        // --noisy: banded (24 levels) + speckled source, for denoise/median review;
        // --banded: banding only (deband review).
        const bool noisy = std::string(argv[i]) == "--noisy";
        if (!noisy && std::string(argv[i]) != "--banded") continue;
        uint32_t st = 12345u;
        for (int y = 0; y < Hh; ++y)
            for (int x = 0; x < W; ++x) {
                float* q = A.at(x, y);
                for (int c = 0; c < 3; ++c) {
                    st = st * 1664525u + 1013904223u;
                    const float n = ((float)(st >> 8) / 16777216.f - 0.5f) * 0.12f;
                    const float spk = (st >> 28) == 0 ? 0.6f : 0.f;  // 1/16 speckles
                    q[c] = std::floor(q[c] * 24.f + 0.5f) / 24.f + (noisy ? n + spk : 0.f);
                }
            }
    }
    const PF_LRect frame{-M, -M, W + M, Hh + M};
    const int tw = W + 2 * M, gap = 6;
    std::vector<std::vector<std::pair<int, double>>> overrides(1);
    for (int i = 0; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--param") {
            int idx = 0;
            double val = 0;
            if (std::sscanf(argv[i + 1], "%d=%lf", &idx, &val) == 2)
                overrides[0].push_back({idx, val});
        }
    }
    auto apply = [&]() {
        for (auto& ov : overrides[0]) {
            PF_ParamDef& p = h.MutableParam(ov.first);
            switch (p.param_type) {
                case PF_Param_FLOAT_SLIDER: p.u.fs_d.value = ov.second; break;
                case PF_Param_POPUP: p.u.pd.value = (A_long)ov.second; break;
                case PF_Param_CHECKBOX: p.u.bd.value = ov.second != 0; break;
                case PF_Param_ANGLE: p.u.ad.value = (PF_Fixed)std::lround(ov.second * 65536.0); break;
                default: break;
            }
        }
    };
    std::vector<RenderResult> frames;
    const int layer_idx = h.LayerParamIndex();
    RenderSpec s;
    s.a = &A;
    bool no_b = false;
    for (int i = 0; i < argc; ++i) no_b = no_b || std::string(argv[i]) == "--no-b";
    s.b = layer_idx > 0 && !no_b ? &B : nullptr;
    s.aux[0] = h.AuxLayerParamIndex(0) > 0 ? &C0 : nullptr;
    s.aux[1] = h.AuxLayerParamIndex(1) > 0 ? &C1 : nullptr;
    s.request = frame;
    s.frame = still ? still_frame : 5;
    if (still) {
        h.ResetParams();
        apply();
        frames.push_back(h.Render(s));
    } else if (kProgressParam > 0) {
        for (double pct : {0.0, 25.0, 50.0, 75.0, 100.0}) {
            h.ResetParams();
            apply();
            h.MutableParam(kProgressParam).u.fs_d.value = pct;
            frames.push_back(h.Render(s));
        }
    } else {
        RenderResult src;
        src.result_rect = PF_LRect{0, 0, W, Hh};
        src.img = A;
        frames.push_back(src);
        h.ResetParams();
        apply();
        frames.push_back(h.Render(s));
        Rng rng(99);
        for (int k = 0; k < 2; ++k) {
            h.ResetParams();
            Randomize(h, rng, W, Hh);
            apply();
            std::printf("  random set %d: {%s}\n", k + 1, Describe(h).c_str());
            frames.push_back(h.Render(s));
        }
    }
    const int sheet_w = (int)frames.size() * (tw + gap) - gap, sheet_h = Hh + 2 * M;
    std::vector<uint8_t> sheet((size_t)sheet_w * sheet_h * 4, 255);
    for (size_t i = 0; i < frames.size(); ++i) {
        if (frames[i].err) std::printf("  frame %zu error: %s\n", i, frames[i].msg.c_str());
        AppendTile(sheet, sheet_w, (int)i * (tw + gap), frames[i], frame, !still);  // a still: over black
    }
    const std::string path = dir + "/" + kSlug + ".png";
    const bool ok = mrdhost::WritePng(path, sheet_w, sheet_h, sheet);
    std::printf("%s %s\n", ok ? "wrote" : "FAILED to write", path.c_str());
    return ok ? 0 : 1;
}

// ------------------------------------------------- arbitrary-data protocol

bool SameValue(MockHost& h, int idx, PF_ArbitraryH a, PF_ArbitraryH b) {
    PF_ArbCompareResult c = PF_ArbCompare_NOT_EQUAL;
    return h.ArbCompare(idx, a, b, &c) == PF_Err_NONE && c == PF_ArbCompare_EQUAL;
}

// The full PF_Cmd_ARBITRARY_CALLBACK set of one arbitrary-data param (INF-10),
// driven through the effect's real EffectMain and the host handle table: NEW =
// the default, COPY, FLATTEN -> UNFLATTEN round trip (and the flat bytes stable),
// truncated / corrupt / empty UNFLATTEN data never fails the load, INTERP hits
// both keyframes, COMPARE, PRINT -> SCAN, no handle leaked.
void CheckArbitrary(MockHost& h, int idx) {
    const std::string ctx = "arbitrary param " + std::to_string(idx);
    const int before = h.HandlesOutstanding();
    PF_ArbitraryH a = nullptr, b = nullptr, c = nullptr, e = nullptr, junk = nullptr;
    if (!Check(h.ArbNew(idx, &a) == PF_Err_NONE && a, "NEW failed", ctx)) return;
    Check(SameValue(h, idx, a, h.ArbDefault(idx)), "NEW is not equal to the default PF_ADD_PARAM was given", ctx);

    std::vector<uint8_t> flat, flat2;
    Check(h.ArbFlatten(idx, a, &flat) == PF_Err_NONE && !flat.empty(), "FLAT_SIZE / FLATTEN failed", ctx);
    Check(h.ArbUnflatten(idx, flat.data(), flat.size(), &b) == PF_Err_NONE && b, "UNFLATTEN failed", ctx);
    Check(b && b != a && SameValue(h, idx, a, b), "FLATTEN -> UNFLATTEN is not the identity", ctx);
    Check(b && h.ArbFlatten(idx, b, &flat2) == PF_Err_NONE && flat2 == flat, "flat bytes are not stable", ctx);
    Check(h.ArbCopy(idx, b, &c) == PF_Err_NONE && c && c != b && SameValue(h, idx, b, c), "COPY is not an equal, separate value",
          ctx);

    // Damaged project data must still load (the effect falls back to its default).
    {
        std::vector<uint8_t> bad = flat;
        std::vector<std::vector<uint8_t>> cases;
        cases.push_back({});
        cases.push_back(std::vector<uint8_t>(flat.begin(), flat.begin() + 3));
        cases.push_back(std::vector<uint8_t>(flat.begin(), flat.end() - 1));
        bad[flat.size() / 2] ^= 0x5A;
        cases.push_back(bad);
        bad = flat;
        bad[0] = 0;
        cases.push_back(bad);
        for (size_t k = 0; k < cases.size(); ++k) {
            junk = nullptr;
            const bool ok = h.ArbUnflatten(idx, cases[k].empty() ? nullptr : cases[k].data(), cases[k].size(), &junk) ==
                                PF_Err_NONE && junk;
            Check(ok, "UNFLATTEN of damaged data returned an error / no value", ctx + " case " + std::to_string(k));
            if (ok) {
                Check(SameValue(h, idx, junk, h.ArbDefault(idx)), "damaged data did not fall back to the default",
                      ctx + " case " + std::to_string(k));
                h.ArbDispose(idx, junk);
            }
        }
    }

    // A different valid value: INTERP at 0 / 1 reproduces the keyframes; COMPARE tells them apart.
    {
        Rng rng(4242);
        uint8_t rf[mrd::kGradFlatMaxBytes];
        const size_t n = RandomStopsFlat(rng, rf);
        Check(h.ArbUnflatten(idx, rf, n, &e) == PF_Err_NONE && e, "UNFLATTEN of a second value failed", ctx);
        if (e) {
            PF_ArbitraryH i0 = nullptr, i1 = nullptr, im = nullptr;
            PF_ArbCompareResult cmp = PF_ArbCompare_EQUAL;
            Check(h.ArbCompare(idx, a, e, &cmp) == PF_Err_NONE && cmp != PF_ArbCompare_EQUAL, "COMPARE of different values says equal", ctx);
            Check(h.ArbInterp(idx, a, e, 0.0, &i0) == PF_Err_NONE && i0 && SameValue(h, idx, i0, a), "INTERP t=0 is not the left keyframe", ctx);
            Check(h.ArbInterp(idx, a, e, 1.0, &i1) == PF_Err_NONE && i1 && SameValue(h, idx, i1, e), "INTERP t=1 is not the right keyframe", ctx);
            Check(h.ArbInterp(idx, a, e, 0.37, &im) == PF_Err_NONE && im && !SameValue(h, idx, im, a) && !SameValue(h, idx, im, e) && im != a && im != e,
                  "INTERP t=.37 is not a new in-between value", ctx);
            for (PF_ArbitraryH x : {i0, i1, im})
                if (x) h.ArbDispose(idx, x);
        }
    }

    // PRINT / SCAN (keyframe text): a printed value scans back to itself; garbage is refused cleanly.
    {
        std::string full, brief;
        PF_ArbitraryH s = nullptr, bad = nullptr;
        Check(h.ArbPrint(idx, a, false, &full) == PF_Err_NONE && !full.empty() && full.find('X') == std::string::npos,
              "PRINT failed / left the buffer unterminated", ctx);
        Check(h.ArbPrint(idx, a, true, &brief) == PF_Err_NONE && !brief.empty() && brief.size() < full.size(), "abbreviated PRINT", ctx);
        Check(h.ArbScan(idx, full, &s) == PF_Err_NONE && s && SameValue(h, idx, s, a), "SCAN(PRINT(x)) != x", ctx);
        Check(h.ArbScan(idx, "not a gradient", &bad) == PF_Err_CANNOT_PARSE_KEYFRAME_TEXT && !bad,
              "SCAN of garbage must return PF_Err_CANNOT_PARSE_KEYFRAME_TEXT", ctx);
        if (s) h.ArbDispose(idx, s);
    }

    for (PF_ArbitraryH x : {a, b, c, e})
        if (x) h.ArbDispose(idx, x);
    Check(h.HandlesOutstanding() == before, "arbitrary-data handles leaked: %g", ctx, h.HandlesOutstanding() - before);
}

// The arbitrary-data callbacks of an effect's analysis value (aegl/analysis.cpp), through the effect's real EffectMain:
// the value is an opaque flat blob the effect's own codec defines, so what can be checked generically is the protocol:
// NEW = the default, FLATTEN -> UNFLATTEN identity with stable bytes, COPY, damaged / empty project data loads as the
// default, COMPARE, PRINT is terminated and SCAN never fails a paste, nothing leaks. (The format itself, a second value,
// INTERP and the render are tested by the effect's own test, tests/host/analysis_stabilize_main.cpp.)
void CheckAnalysisArb(MockHost& h, int idx) {
    const std::string ctx = "analysis param " + std::to_string(idx);
    const int before = h.HandlesOutstanding();
    PF_ArbitraryH a = nullptr, b = nullptr, c = nullptr, s = nullptr, junk = nullptr;
    if (!Check(h.ArbNew(idx, &a) == PF_Err_NONE && a, "NEW failed", ctx)) return;
    Check(SameValue(h, idx, a, h.ArbDefault(idx)), "NEW is not equal to the default PF_ADD_PARAM was given", ctx);
    std::vector<uint8_t> flat, flat2;
    Check(h.ArbFlatten(idx, a, &flat) == PF_Err_NONE && !flat.empty() && flat.size() <= 256, "FLAT_SIZE / FLATTEN failed", ctx);
    Check(h.ArbUnflatten(idx, flat.data(), flat.size(), &b) == PF_Err_NONE && b && b != a && SameValue(h, idx, a, b),
          "FLATTEN -> UNFLATTEN is not the identity", ctx);
    Check(b && h.ArbFlatten(idx, b, &flat2) == PF_Err_NONE && flat2 == flat, "flat bytes are not stable", ctx);
    Check(h.ArbCopy(idx, b, &c) == PF_Err_NONE && c && c != b && SameValue(h, idx, b, c), "COPY is not an equal, separate value", ctx);
    {
        std::vector<std::vector<uint8_t>> cases;
        cases.push_back({});
        cases.push_back(std::vector<uint8_t>(flat.begin(), flat.begin() + 3));
        cases.push_back(std::vector<uint8_t>(flat.begin(), flat.end() - 1));
        std::vector<uint8_t> bad = flat;
        bad[flat.size() / 2] ^= 0x5A;
        cases.push_back(bad);
        bad = flat;
        bad[0] = 0;
        cases.push_back(bad);
        cases.push_back(std::vector<uint8_t>(5000, 0xEE));  // foreign data
        for (size_t k = 0; k < cases.size(); ++k) {
            junk = nullptr;
            const bool ok = h.ArbUnflatten(idx, cases[k].empty() ? nullptr : cases[k].data(), cases[k].size(), &junk) == PF_Err_NONE && junk;
            Check(ok, "UNFLATTEN of damaged data returned an error / no value", ctx + " case " + std::to_string(k));
            if (ok) {
                Check(SameValue(h, idx, junk, h.ArbDefault(idx)), "damaged data did not fall back to the default", ctx + " case " + std::to_string(k));
                h.ArbDispose(idx, junk);
            }
        }
    }
    std::string text;
    Check(h.ArbPrint(idx, a, false, &text) == PF_Err_NONE && !text.empty() && text.find('X') == std::string::npos,
          "PRINT failed / left the buffer unterminated", ctx);
    Check(h.ArbScan(idx, text, &s) == PF_Err_NONE && s && SameValue(h, idx, s, h.ArbDefault(idx)),
          "SCAN of text must read as the empty analysis, never an error", ctx);
    PF_ArbCompareResult cmp = PF_ArbCompare_NOT_EQUAL;
    Check(h.ArbCompare(idx, a, a, &cmp) == PF_Err_NONE && cmp == PF_ArbCompare_EQUAL, "COMPARE of a value with itself", ctx);
    for (PF_ArbitraryH x : {a, b, c, s})
        if (x) h.ArbDispose(idx, x);
    Check(h.HandlesOutstanding() == before, "analysis-data handles leaked: %g", ctx, h.HandlesOutstanding() - before);
}

// MRD Gradient Stops only: the stop set the host holds reaches the pixels.
// Needs the layout of effects/gradient_stops/effect.toml (asserted first).
void CheckGradientStopsRender(MockHost& h, const Image& A) {
    const std::string ctx = "gradient_stops render";
    if (!Check(h.NumParams() == 9 && h.Param(4).param_type == PF_Param_ARBITRARY_DATA && h.Param(8).param_type == PF_Param_FLOAT_SLIDER,
               "gradient_stops manifest layout changed: update CheckGradientStopsRender", ctx))
        return;
    const int row = 20;
    const int W = A.w;
    auto render = [&](bool gpu = false) {
        RenderSpec s;
        s.a = &A;
        s.request = PF_LRect{0, 0, A.w, A.h};
        s.depth = Depth::k32;
        s.gpu = gpu;
        return h.Render(s);
    };
    auto set_stops = [&](const mrd::GradStops& g) {
        uint8_t flat[mrd::kGradFlatMaxBytes];
        const size_t n = mrd::GradFlatten(g, flat, sizeof flat);
        PF_ArbitraryH ah = nullptr;
        if (Check(h.ArbUnflatten(4, flat, n, &ah) == PF_Err_NONE && ah, "UNFLATTEN failed", ctx)) h.SetArbitrary(4, ah);
    };
    // A red -> blue gradient across the whole layer, Linear shape, no repeat, opacity 100.
    h.ResetParams();
    h.SetPoint(2, 0.0, row);
    h.SetPoint(3, (double)W, row);
    const mrd::GradStops rb = mrd::GradFromList(std::vector<float>{0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f}.data(), 2);
    set_stops(rb);
    const RenderResult r = render();
    if (!Check(r.err == PF_Err_NONE, ("render error: " + r.msg).c_str(), ctx)) return;
    bool ok = true;
    for (int x : {0, 7, W / 2, W - 3}) {
        const float t = (x + 0.5f) / (float)W;
        const float* p = r.img.at(x - r.result_rect.left, row - r.result_rect.top);
        ok = ok && std::fabs(p[0] - (1.f - t)) < 2e-4f && std::fabs(p[2] - t) < 2e-4f && std::fabs(p[1]) < 1e-5f && p[3] == 1.f;
    }
    Check(ok, "the gradient the host holds (red -> blue) is not what rendered", ctx);
    // A keyframe interpolation result renders as the stop set INTERP produced (PRINT it back and sample).
    PF_ArbitraryH left = nullptr, right = nullptr, mid = nullptr;
    uint8_t f1[mrd::kGradFlatMaxBytes], f2[mrd::kGradFlatMaxBytes];
    const mrd::GradStops gw = mrd::GradFromList(std::vector<float>{0.f, 0.f, 1.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f}.data(), 2);
    const size_t n1 = mrd::GradFlatten(rb, f1, sizeof f1), n2 = mrd::GradFlatten(gw, f2, sizeof f2);
    if (Check(h.ArbUnflatten(4, f1, n1, &left) == PF_Err_NONE && h.ArbUnflatten(4, f2, n2, &right) == PF_Err_NONE &&
                  h.ArbInterp(4, left, right, 0.25, &mid) == PF_Err_NONE && mid,
              "INTERP failed", ctx)) {
        std::vector<uint8_t> flat;
        mrd::GradStops want;
        h.ArbFlatten(4, mid, &flat);
        mrd::GradUnflatten(flat.data(), flat.size(), &want);
        h.SetArbitrary(4, mid);
        const RenderResult q = render();
        bool ok2 = q.err == PF_Err_NONE;
        for (int x : {3, W / 3, W - 5}) {
            const float t = (x + 0.5f) / (float)W;
            const mrd::F4 c = mrd::GradSample(want, t, false);
            const float* p = q.img.at(x - q.result_rect.left, row - q.result_rect.top);
            ok2 = ok2 && std::fabs(p[0] - c.r) < 2e-4f && std::fabs(p[1] - c.g) < 2e-4f && std::fabs(p[2] - c.b) < 2e-4f;
        }
        Check(ok2, "an interpolated stop set does not render as its decoded self", ctx);
    }
    if (left) h.ArbDispose(4, left);
    if (right) h.ArbDispose(4, right);
    // The keyframe-less default renders too (no value set: the handle PF_ADD_PARAM was given).
    h.ResetParams();
    const RenderResult d = render();
    Check(d.err == PF_Err_NONE && NonFinite(d.img) == 0, "default stop set does not render", ctx);
}

// MRD Z Defocus only: Depth Smooth must not slide the depth toward 0 at the layer's edges (the in-host report: a red ring
// along the frame border with Depth Source = Estimated, Depth Smooth 50, Show = In Focus Zone). A layer with the same
// color in every column has an estimate that does not depend on x, so with edge-repeated smoothing the Blur Amount map
// is the same in every column of a row, border columns included; a smoothing that fades the plane across the border
// makes the left and right borders differ from the middle. The Layer Brightness source (no Depth layer: the layer's own
// brightness, here a flat 0.7 with Focus Depth 45, Depth of Field 10, Blur Falloff 50: a uniform Blur Amount of 0.4) keeps its original fade unless Extend Depth
// Edges is on. CPU and GPU. Needs the layout of effects/z_defocus/effect.toml.
void CheckZDefocusDepthEdges(MockHost& h) {
    const std::string ctx = "z_defocus depth edges";
    if (!Check(h.NumParams() >= 16 && h.Param(3).param_type == PF_Param_FLOAT_SLIDER &&
                   h.Param(6).param_type == PF_Param_FLOAT_SLIDER && h.Param(12).param_type == PF_Param_POPUP && h.Param(14).param_type == PF_Param_POPUP &&
                   h.Param(15).param_type == PF_Param_CHECKBOX,
               "z_defocus manifest layout changed: update CheckZDefocusDepthEdges", ctx))
        return;
    const int W = 64, Hh = 48;
    Image ramp(W, Hh), flat(W, Hh);
    for (int y = 0; y < Hh; ++y)
        for (int x = 0; x < W; ++x) {
            float* p = ramp.at(x, y);
            p[0] = p[1] = p[2] = 0.35f + 0.3f * (float)y / (float)Hh;  // a vertical ramp: still the same in every column
            p[3] = 1.f;
            float* q = flat.at(x, y);
            q[0] = q[1] = q[2] = 0.7f;
            q[3] = 1.f;
        }
    struct Map {
        double spread = 0, lo = 1e9, hi = -1e9;
        bool ok = false;
    };
    auto probe = [&](const Image& in, int source, bool extend, bool use_gpu, const std::string& c) {
        h.ResetParams();
        h.MutableParam(3).u.fs_d.value = 20.0;   // Depth Smooth
        h.MutableParam(4).u.fs_d.value = 45.0;   // Focus Depth
        h.MutableParam(6).u.fs_d.value = 50.0;   // Blur Falloff: a flat 0.7 is (0.7 - 0.45 - 0.05) / 0.5 = 0.4 of Max Blur
        h.MutableParam(12).u.pd.value = 2;       // Show = Blur Amount
        h.MutableParam(14).u.pd.value = source;  // Depth Source
        h.MutableParam(15).u.bd.value = extend ? 1 : 0;
        RenderSpec s;
        s.a = &in;
        s.request = PF_LRect{0, 0, W, Hh};
        s.depth = Depth::k32;
        s.frame = 3;
        s.gpu = use_gpu;
        const RenderResult r = h.Render(s);
        Map m;
        if (!Check(r.err == PF_Err_NONE, ("render error: " + r.msg).c_str(), c)) return m;
        m.ok = true;
        for (int y = 0; y < Hh; ++y) {
            float rlo = 1e9f, rhi = -1e9f;
            for (int x = 0; x < W; ++x) {
                const float v = r.img.at(x - r.result_rect.left, y - r.result_rect.top)[0];
                rlo = std::min(rlo, v);
                rhi = std::max(rhi, v);
            }
            m.spread = std::max(m.spread, (double)(rhi - rlo));
            m.lo = std::min(m.lo, (double)rlo);
            m.hi = std::max(m.hi, (double)rhi);
        }
        return m;
    };
    for (int use_gpu = 0; use_gpu < 2; ++use_gpu) {
        const std::string c = ctx + (use_gpu ? " gpu" : " cpu");
        // Estimated: always edge-repeated (there is no switch for it).
        const Map est = probe(ramp, 3, false, use_gpu != 0, c + " estimated");
        if (est.ok) {
            Check(est.hi > est.lo + 0.05, "the estimate of a vertical ramp is flat: the check proves nothing", c, est.lo, est.hi);
            Check(est.spread < 2e-3, "Depth Smooth changes the Blur Amount across a row (the plane fades at the border): max spread %.3g",
                  c + " estimated", est.spread);
        }
        // Layer Brightness: the original fade (a ring) unless Extend Depth Edges.
        const Map old = probe(flat, 2, false, use_gpu != 0, c + " layer brightness");
        const Map ext = probe(flat, 2, true, use_gpu != 0, c + " layer brightness, extended");
        if (old.ok) Check(old.spread > 0.1, "Layer Brightness with Extend Depth Edges off must keep its fade at the border: spread %.3g",
                          c + " layer brightness", old.spread);
        if (ext.ok) {
            Check(ext.spread < 2e-3 && std::fabs(ext.lo - 0.4) < 2e-3 && std::fabs(ext.hi - 0.4) < 2e-3,
                  "Extend Depth Edges must leave a flat depth flat to the border: spread %.3g", c + " layer brightness, extended",
                  ext.spread);
        }
    }
}

// The manifest's `enabled_when` rules (aegl/ui_rules.h) through the plug-in's real EffectMain: PF_OutFlag_SEND_UPDATE_PARAMS_UI
// declared exactly when rules exist, exactly the controlling params supervised, and for every combination of the
// controlling values PF_Cmd_UPDATE_PARAMS_UI and PF_Cmd_USER_CHANGED_PARAM grey out / re-enable exactly the rule's
// target (one PF_UpdateParamUI per rule, no value changed). Effects without rules must answer both with no UI call.
void CheckUiRules(MockHost& h) {
    using namespace fxtest_cfg;
    const std::string ctx = "enabled_when rules";
    // An analysis (Analyze button + status line, CheckAnalysisArb) also needs UPDATE_PARAMS_UI, and its buttons are
    // supervised (a click reaches USER_CHANGED_PARAM only then): both are part of the exact sets below.
    bool has_analysis = false;
    for (int i = 1; i < h.NumParams(); ++i) has_analysis = has_analysis || IsAnalysisArb(h.Param(i));
    Check(((h.out_flags() & PF_OutFlag_SEND_UPDATE_PARAMS_UI) != 0) == (kNumUiRules > 0 || kAiParam > 0 || has_analysis),
          "PF_OutFlag_SEND_UPDATE_PARAMS_UI must be set exactly for effects with enabled_when rules, a depth AI status or an analysis", ctx);
    std::vector<bool> controller((size_t)h.NumParams(), false);
    if (has_analysis)
        for (int i = 1; i < h.NumParams(); ++i)
            if (h.Param(i).param_type == PF_Param_BUTTON) controller[(size_t)i] = true;
    for (int r = 0; r < kNumUiRules; ++r)
        for (int c = 0; c < kUiRules[r].n; ++c) controller[(size_t)kUiRules[r].cond[c].param] = true;
    if (kAiParam) controller[(size_t)kAiParam] = true;  // the depth AI status follows this popup
    for (int i = 1; i < h.NumParams(); ++i)
        Check(((h.Param(i).flags & PF_ParamFlag_SUPERVISE) != 0) == controller[(size_t)i],
              "PF_ParamFlag_SUPERVISE must be set exactly on the params that control an enabled_when rule: param %g", ctx, i);
    h.ResetParams();
    h.ClearUiUpdates();
    Check(h.UpdateParamsUi() == PF_Err_NONE && h.UserChangedParam(1) == PF_Err_NONE, "UPDATE_PARAMS_UI / USER_CHANGED_PARAM failed", ctx);
    if (kNumUiRules == 0) {
        Check(h.UiUpdates() == (kAiParam ? 1 : 0), "an effect without enabled_when rules called PF_UpdateParamUI %g times", ctx, h.UiUpdates());
        return;
    }
    for (int r = 0; r < kNumUiRules; ++r) {
        const aegl::UiRule& rule = kUiRules[r];
        // Every combination of the rule's controlling values (popup 1..n, checkbox 0 / 1).
        std::vector<int> ctl_idx, ctl_n, ctl_lo;
        for (int c = 0; c < rule.n; ++c) {
            const int idx = rule.cond[c].param;
            if (std::find(ctl_idx.begin(), ctl_idx.end(), idx) != ctl_idx.end()) continue;
            const PF_ParamDef& p = h.Param(idx);
            ctl_idx.push_back(idx);
            ctl_lo.push_back(p.param_type == PF_Param_POPUP ? 1 : 0);
            ctl_n.push_back(p.param_type == PF_Param_POPUP ? (int)p.u.pd.num_choices : 2);
        }
        long combos = 1;
        for (int n : ctl_n) combos *= n;
        for (long k = 0; k < combos; ++k) {
            h.ResetParams();
            long rest = k;
            for (size_t j = 0; j < ctl_idx.size(); ++j) {
                const int v = ctl_lo[j] + (int)(rest % ctl_n[j]);
                rest /= ctl_n[j];
                PF_ParamDef& p = h.MutableParam(ctl_idx[j]);
                if (p.param_type == PF_Param_POPUP) p.u.pd.value = v;
                else p.u.bd.value = v;
            }
            const bool want = aegl::UiRuleEnabled(rule, [&](int idx) {
                const PF_ParamDef& p = h.Param(idx);
                return p.param_type == PF_Param_POPUP ? (int)p.u.pd.value : (int)p.u.bd.value;
            });
            const std::string c = ctx + " rule " + std::to_string(r) + " combo " + std::to_string(k);
            for (int via = 0; via < 2; ++via) {
                h.ClearUiUpdates();
                const PF_Err e = via == 0 ? h.UpdateParamsUi() : h.UserChangedParam(ctl_idx[0]);
                if (!Check(e == PF_Err_NONE, "the command failed", c)) continue;
                Check(h.UiUpdates() == kNumUiRules + (kAiParam ? 1 : 0), "one PF_UpdateParamUI per rule (+ one for the depth AI status) expected, got %g", c, h.UiUpdates());
                Check(h.UiTouched(rule.target) && h.UiDisabled(rule.target) == !want,
                      via == 0 ? "UPDATE_PARAMS_UI: the target's enabled state does not follow the rule"
                               : "USER_CHANGED_PARAM: the target's enabled state does not follow the rule",
                      c);
            }
        }
    }
    h.ResetParams();
}

// MRD Z Defocus: with Depth Source = Estimated the Depth layer and Extend Depth Edges are greyed out (the estimate needs
// neither), with a Depth layer / Layer Brightness they are not; Depth Is stays enabled for every source. Independent of the
// generated rule table. Needs the layout of effects/z_defocus/effect.toml.
void CheckZDefocusUi(MockHost& h) {
    const std::string ctx = "z_defocus ui";
    if (!Check(h.NumParams() >= 16 && h.Param(1).param_type == PF_Param_LAYER && h.Param(14).param_type == PF_Param_POPUP &&
                   h.Param(15).param_type == PF_Param_CHECKBOX && (h.Param(14).flags & PF_ParamFlag_SUPERVISE),
               "z_defocus manifest layout changed: update CheckZDefocusUi", ctx))
        return;
    for (int source = 1; source <= 4; ++source) {
        h.ResetParams();
        h.MutableParam(14).u.pd.value = source;
        h.ClearUiUpdates();
        Check(h.UpdateParamsUi() == PF_Err_NONE, "UPDATE_PARAMS_UI failed", ctx);
        const bool estimated = source >= 3;  // Estimated (Classic) and Estimated (AI)
        const std::string c = ctx + " source " + std::to_string(source);
        Check(h.UiTouched(1) && h.UiDisabled(1) == estimated, "the Depth layer must be greyed out exactly for the Estimated sources", c);
        Check(h.UiTouched(15) && h.UiDisabled(15) == estimated, "Extend Depth Edges must be greyed out exactly for the Estimated sources", c);
        Check(!h.UiDisabled(2) && !h.UiDisabled(3) && !h.UiDisabled(4) && !h.UiDisabled(14),
              "Depth Is, Depth Smooth, Focus Depth and Depth Source stay enabled for every source", c);
    }
    h.ResetParams();
}

// ---------------------------------------------------------------- the depth AI source (manifest `depth_ai_item`)

#ifdef MRD_FX_PLUGIN
// <folder holding the .plugin>/Models/DepthAnythingV2SmallF16.mlmodelc exists (the build compiles it there).
bool DepthModelBuilt() {
    std::string p = MRD_FX_PLUGIN;
    const size_t at = p.rfind(".plugin/");
    if (at == std::string::npos) return false;
    p = p.substr(0, p.rfind('/', at)) + "/Models/DepthAnythingV2SmallF16.mlmodelc";
    struct stat st;
    return ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
#else
bool DepthModelBuilt() { return false; }
#endif

// An effect with an Estimated (AI) depth source (MRD Depth Estimate's Method, the Z effects' Depth Source). Two phases, in this
// order, because the process-wide network loads once and keeps loaded:
//   1  the model is NOT there (MRD_DEPTH_MODEL_DIR points nowhere): choosing the AI item must say so in the popup's name
//      (PF_UpdateParamUI) and must still render — exactly the Classic estimate, on the CPU and the GPU path — never an error;
//   2  the model is there: no status text, the AI render is finite and repeatable, differs from the Classic one (it is another
//      estimator), the GPU path agrees with the CPU path, and a sub-rect render equals the crop of the full one.
// `spec` carries the layers (A, and B when the effect has a layer param). Sets and restores MRD_DEPTH_MODEL_DIR.
// aegl::FillWipeEdge's mapping of the manifest's units into the engine (review 2026-11-06: the CPU and GPU paths share
// it, so parity cannot see a mistake there): Gradient Angle 0 down / 90 left to right over the layer, % to field units,
// a glow channel dropped by a 0 width scale or a 0 colour, the reach, the noise cell / phase, the neutral defaults, and
// Auto Transition over a span (forward and time-reversed). Runs once, on a wipe with the edge block.
void CheckWipeEdgeMapping() {
    using namespace fxtest_cfg;
    if (kDirParam == 0) return;
    const std::string ctx = "wipe edge mapping";
    std::vector<unsigned char> mem(sizeof(aegl::Recipe), 0);  // a big POD: zeroed, off the stack
    aegl::Recipe& rec = *reinterpret_cast<aegl::Recipe*>(mem.data());
    int idx[aegl::kWipeEdgeSlots];
    for (int i = 0; i < aegl::kWipeEdgeSlots; ++i) idx[i] = i + 1;
    auto near = [](double a, double b) { return std::fabs(a - b) < 1e-6; };
    float prog = 0.25f;
    mrd::WipeEdge e;
    aegl::FillWipeEdge(rec, idx, 200.f, 100.f, &prog, &e);  // every value 0: what a saved project reopens with
    Check(e.active == 0 && e.swap == 0 && e.grad_add == 0.f && e.reach == 0.f && prog == 0.25f,
          "the neutral values do not leave the wipe as it was", ctx);
    auto v = [&](int slot) -> double& { return rec.v[idx[slot]]; };
    v(aegl::kWE_Dir) = 2;
    v(aegl::kWE_GradAdd) = 3;
    v(aegl::kWE_GradAngle) = 90;
    v(aegl::kWE_BorderWidth) = 20;
    v(aegl::kWE_BorderOpacity) = 50;
    v(aegl::kWE_BorderSoftness) = 4;
    v(aegl::kWE_BorderShift) = -10;
    rec.col[idx[aegl::kWE_BorderColor]][0] = 0.5f;
    rec.col[idx[aegl::kWE_BorderColor]][1] = 0.25f;
    rec.col[idx[aegl::kWE_BorderColor]][2] = 1.f;
    v(aegl::kWE_GlowAmount) = 2;
    v(aegl::kWE_GlowWidth) = 10;
    v(aegl::kWE_GlowWidthR) = 1;
    v(aegl::kWE_GlowWidthG) = 0;  // a 0 width scale drops green ...
    v(aegl::kWE_GlowWidthB) = 2;
    rec.col[idx[aegl::kWE_GlowColor]][0] = 1.f;
    rec.col[idx[aegl::kWE_GlowColor]][1] = 0.5f;
    rec.col[idx[aegl::kWE_GlowColor]][2] = 0.f;  // ... and a 0 colour drops blue, whatever its width
    v(aegl::kWE_GlowNoise) = 0.5;
    v(aegl::kWE_GlowNoiseFreq) = 16;
    v(aegl::kWE_GlowNoiseSpeed) = 2;
    rec.time_sec = 1.5;
    aegl::FillWipeEdge(rec, idx, 200.f, 100.f, &prog, &e);
    Check(prog == 0.25f && e.swap == 1 && e.active == 1, "Direction / Auto Transition off / active", ctx);
    // (cos 90 deg is -4.4e-8 in float, so the ramp's minimum lands a few 1e-6 below 0 over the 100 px height.)
    Check(e.grad_add == 3.f && near(e.grad_dx, 1.0) && std::fabs(e.grad_dy) < 1e-6 && std::fabs(e.grad_min) < 1e-4 &&
              near(e.grad_inv_range, 1.0 / 200.0),
          "Gradient Angle 90 is not left to right over the layer's width", ctx);
    Check(near(e.border_half, 0.1) && near(e.border_soft, 0.04) && near(e.border_shift, -0.1) &&
              near(e.border_opacity, 0.5) && e.border_r == 0.5f && e.border_g == 0.25f && e.border_b == 1.f,
          "Border Width / Softness / Shift / Opacity are not % of the wipe's travel", ctx);
    Check(near(e.glow_r, 2.0) && near(e.glow_inv_wr, 10.0) && e.glow_g == 0.f && e.glow_b == 0.f,
          "the glow's channels (brightness x colour, 1 / width; dropped at 0 width or colour)", ctx);
    Check(near(e.reach, 0.1 + 0.1 + 3 * 0.1), "the reach is |shift| + half width + 3 glow widths", ctx, e.reach);
    Check(near(e.noise_amp, 0.5) && near(e.noise_cell, 100.0 / 16.0) && near(e.noise_phase, 3.0),
          "the noise's amount / cell (layer height / frequency) / phase (time x speed)", ctx);
    v(aegl::kWE_GradAngle) = 0;
    aegl::FillWipeEdge(rec, idx, 200.f, 100.f, &prog, &e);
    Check(std::fabs(e.grad_dx) < 1e-6 && near(e.grad_dy, 1.0) && near(e.grad_inv_range, 1.0 / 100.0),
          "Gradient Angle 0 is not downward over the layer's height", ctx);
    // Auto Transition over a span: in point 1 s, 2 s long, at 2 s, 24 fps: (2 - 1) / (2 - 1/24); reversed: 1 - that.
    v(aegl::kWE_Auto) = 1;
    rec.span_known = 1;
    rec.span_in_sec = 1.0;
    rec.span_dur_sec = 2.0;
    rec.time_sec = 2.0;
    rec.time_step = 100;
    rec.time_scale = 2400;
    aegl::FillWipeEdge(rec, idx, 200.f, 100.f, &prog, &e);
    Check(std::fabs(prog - 1.0 / (2.0 - 1.0 / 24.0)) < 1e-6, "Auto Transition over the span: %g", ctx, prog);
    rec.time_step = -100;
    aegl::FillWipeEdge(rec, idx, 200.f, 100.f, &prog, &e);
    Check(std::fabs(prog - (1.0 - 1.0 / (2.0 - 1.0 / 24.0))) < 1e-6,
          "a time-reversed layer's Auto Transition does not run in comp order: %g", ctx, prog);
}

void CheckDepthAi(MockHost& h, bool gpu, const RenderSpec& spec) {
    using namespace fxtest_cfg;
    if (kAiParam == 0) return;
    const std::string ctx0 = "depth ai";
    const std::string label = h.Param(kAiParam).PF_DEF_NAME;
    const int classic = kAiItem - 1, n_items = (int)h.Param(kAiParam).u.pd.num_choices;
    const char* orig = std::getenv("MRD_DEPTH_MODEL_DIR");
    const std::string saved = orig ? orig : "";
    auto set_item = [&](int item) {
        h.ResetParams();
        h.MutableParam(kAiParam).u.pd.value = item;
    };
    auto render = [&](int item, bool use_gpu, const PF_LRect* roi) {
        set_item(item);
        RenderSpec r = spec;
        r.depth = Depth::k32;
        r.frame = 3;
        r.gpu = use_gpu;
        if (roi) r.request = *roi;
        return h.Render(r);
    };
    // The name the popup shows while the AI item is chosen and the model cannot be used.
#ifdef MRD_HOST_METAL
    const std::string why = " (AI model missing)";   // Core ML is there, the model file is not
#else
    const std::string why = " (no AI here)";         // the rig's stub network: never ready
#endif

    // The cache key (GuidMixInPtr bytes) of the AI and the Classic renders without the model (CPU): the AI item's key must
    // change once the model works (a fallback frame must not be served then), the Classic item's must not.
    std::vector<uint8_t> key_ai_missing, key_cl_missing;
    // ---- phase 1: no model
    setenv("MRD_DEPTH_MODEL_DIR", "/nonexistent/meridian-depth-model", 1);
    for (int item = 1; item <= n_items; ++item) {
        const std::string c = ctx0 + " missing, item " + std::to_string(item);
        set_item(item);
        h.ClearUiUpdates();
        Check(h.UpdateParamsUi() == PF_Err_NONE && h.UserChangedParam(kAiParam) == PF_Err_NONE, "UI command failed", c);
        Check(h.UiName(kAiParam) == (item == kAiItem ? label + why : label),
              "the popup's name must say the AI model is missing exactly while its AI item is chosen", c);
    }
    for (int use_gpu = 0; use_gpu < (gpu ? 2 : 1); ++use_gpu) {
        const std::string c = ctx0 + " missing" + (use_gpu ? " gpu" : " cpu");
        const RenderResult ai = render(kAiItem, use_gpu != 0, nullptr);
        const RenderResult cl = render(classic, use_gpu != 0, nullptr);
        if (Check(ai.err == PF_Err_NONE, ("render with the AI item and no model failed: " + ai.msg).c_str(), c) &&
            Check(cl.err == PF_Err_NONE, ("classic render failed: " + cl.msg).c_str(), c)) {
            Check(NonFinite(ai.img) == 0, "a missing model left %g non-finite values", c, (double)NonFinite(ai.img));
            if (!use_gpu) {
                key_ai_missing = ai.guid;
                key_cl_missing = cl.guid;
                Check(ai.guid_mixed && cl.guid_mixed, "an effect with a depth AI item must mix its cache key in every pre-render", c);
            }
            const Diff d = Compare(ai, cl, 0.0, false);
            Check(d.max == 0.0 && std::memcmp(&ai.result_rect, &cl.result_rect, sizeof(PF_LRect)) == 0,
                  "with the model missing the AI item must render exactly the Classic estimate: max difference %.3g", c, d.max);
        }
        Check(h.gpu_worlds_outstanding == 0, "GPU scratch worlds leaked: %g", c, h.gpu_worlds_outstanding);
    }

    // ---- phase 2: the model (the build compiles it next to the plug-ins)
    if (orig) setenv("MRD_DEPTH_MODEL_DIR", saved.c_str(), 1); else unsetenv("MRD_DEPTH_MODEL_DIR");
    if (!DepthModelBuilt()) {
        std::printf("  depth ai: the model is not built next to the plug-ins: the with-model checks are skipped\n");
        return;
    }
    // A model that was missing is looked for again after 2 s.
    std::this_thread::sleep_for(std::chrono::milliseconds(2300));
    set_item(kAiItem);
    h.ClearUiUpdates();
    Check(h.UpdateParamsUi() == PF_Err_NONE && h.UiName(kAiParam) == label, "with the model there the popup keeps its plain name", ctx0 + " model");
    const auto t0 = std::chrono::steady_clock::now();
    const RenderResult first = render(kAiItem, false, nullptr);  // loads the model
    const double load_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  depth ai: first AI render (model load included) %.2f s\n", load_s);
    if (!Check(first.err == PF_Err_NONE, ("AI render failed: " + first.msg).c_str(), ctx0 + " model")) return;
    const RenderResult again = render(kAiItem, false, nullptr);
    const RenderResult cl = render(classic, false, nullptr);
    Check(NonFinite(first.img) == 0, "AI render: %g non-finite values", ctx0 + " model", (double)NonFinite(first.img));
    Check(Compare(first, again, 0.0, false).max == 0.0, "the AI render must be repeatable bit for bit", ctx0 + " model");
    Check(Compare(first, cl, 1e-4, false).over > 0, "the AI render must differ from the Classic one (it is another estimator)", ctx0 + " model");
    Check(!key_ai_missing.empty() && first.guid != key_ai_missing,
          "the AI item's cache key must differ between the fallback (no model) and the network", ctx0 + " model");
    Check(!key_cl_missing.empty() && cl.guid == key_cl_missing,
          "the Classic item's cache key must not depend on the model", ctx0 + " model");
    Check(h.UserChangedParam(kAiParam) == PF_Err_NONE && h.UiName(kAiParam) == label, "no status text once the model has loaded", ctx0 + " model");
    // A sub-rect render of the AI estimate = the crop of the full render.
    const PF_LRect roi{5, 7, 55, 40};
    const RenderResult part = render(kAiItem, false, &roi);
    if (Check(part.err == PF_Err_NONE, ("AI roi render failed: " + part.msg).c_str(), ctx0 + " model")) {
        const Diff d = Compare(part, first, 0.0, false);
        Check(d.max == 0.0, "an AI sub-rect render must equal the crop of the full render: max difference %.3g", ctx0 + " model", d.max);
    }
    if (gpu) {
        const RenderResult g = render(kAiItem, true, nullptr);
        if (Check(g.err == PF_Err_NONE, ("AI gpu render failed: " + g.msg).c_str(), ctx0 + " model gpu")) {
            Check(NonFinite(g.img) == 0, "AI gpu render: %g non-finite values", ctx0 + " model gpu", (double)NonFinite(g.img));
            const Diff d = Compare(g, first, 0.0, false);
            // The two paths run the same network on cells that agree to float ulps; a few input bytes round differently, and
            // the network turns that into a few 1e-3 of difference in a few places. Look at the numbers when this moves.
            std::printf("  depth ai: gpu vs cpu max %.3g, mean-ish values over 0.02: %ld of %ld\n", d.max,
                        Compare(g, first, 0.02, false).over, d.n);
            Check(Compare(g, first, 0.05, false).over <= d.n / 100, "the AI gpu path must agree with the CPU path (1%% of values over 0.05): %g values over", ctx0 + " model gpu",
                  (double)Compare(g, first, 0.05, false).over);
        }
        Check(h.gpu_worlds_outstanding == 0, "GPU scratch worlds leaked: %g", ctx0 + " model gpu", h.gpu_worlds_outstanding);
    }
    h.ResetParams();
}

}  // namespace

int main(int argc, char** argv) {
    using namespace fxtest_cfg;
    MockHost h(EffectMain);
    if (argc >= 3 && std::string(argv[1]) == "--dump") {
        if (h.GlobalSetup() || h.ParamsSetup()) return 1;
        return Dump(h, argv[2], argc, argv);
    }

    std::printf("fxtest %s\n", kSlug);
    if (!Check(h.GlobalSetup() == PF_Err_NONE, "GLOBAL_SETUP failed", "setup")) return 1;
    Check((h.out_flags2() & PF_OutFlag2_SUPPORTS_THREADED_RENDERING) != 0,
          "SUPPORTS_THREADED_RENDERING not declared", "setup");
    Check((h.out_flags2() & PF_OutFlag2_SUPPORTS_SMART_RENDER) != 0,
          "SUPPORTS_SMART_RENDER not declared", "setup");
    Check((h.out_flags2() & PF_OutFlag2_FLOAT_COLOR_AWARE) != 0,
          "FLOAT_COLOR_AWARE not declared", "setup");
    if (!Check(h.ParamsSetup() == PF_Err_NONE, "PARAMS_SETUP failed", "setup")) return 1;
    std::string about;
    Check(h.About(&about) == PF_Err_NONE && !about.empty(), "ABOUT failed", "setup");

    // Arbitrary-data params (INF-10): the Effect Controls UI is registered and
    // PF_OutFlag_CUSTOM_UI declared exactly for them, and every callback works.
    {
        bool has_arb = false, has_analysis = false;
        for (int i = 1; i < h.NumParams(); ++i) {
            has_arb = has_arb || IsStopsArb(h.Param(i));
            has_analysis = has_analysis || IsAnalysisArb(h.Param(i));
        }
        Check(h.ui_registered() == has_arb,
              has_arb ? "an arbitrary-data param must register its Effect Controls UI (register_ui)"
                      : "register_ui called by an effect without custom UI",
              "setup");
        Check(((h.out_flags() & PF_OutFlag_CUSTOM_UI) != 0) == has_arb,
              "PF_OutFlag_CUSTOM_UI must be set exactly for effects with a gradient-stops param", "setup");
        // An analysis (hidden data + buttons + a status line) is rewritten from UPDATE_PARAMS_UI and mixes the analysis it
        // renders from into the cache key: both declared exactly for those effects.
        Check(((h.out_flags() & PF_OutFlag_SEND_UPDATE_PARAMS_UI) != 0) ==
                  (has_analysis || fxtest_cfg::kNumUiRules > 0 || fxtest_cfg::kAiParam > 0),
              "PF_OutFlag_SEND_UPDATE_PARAMS_UI must be set exactly for effects with an analysis, enabled_when rules or a depth AI status", "setup");
        for (int i = 1; i < h.NumParams(); ++i) {
            if (IsStopsArb(h.Param(i))) CheckArbitrary(h, i);
            if (IsAnalysisArb(h.Param(i))) CheckAnalysisArb(h, i);
        }
    }

    bool gpu = false;
    if (kHasGpu) {
        std::string why;
        gpu = h.GpuSetup(&why);
        Check(gpu, ("GPU_DEVICE_SETUP (OpenCL): " + why).c_str(), "gpu-setup");
        Check((h.out_flags2() & PF_OutFlag2_SUPPORTS_GPU_RENDER_F32) != 0,
              "GPU kernels present but GLOBAL_SETUP lacks GPU_RENDER_F32", "setup");
    } else {
        Check((h.out_flags2() & PF_OutFlag2_SUPPORTS_GPU_RENDER_F32) == 0,
              "GPU_RENDER_F32 declared without GPU kernels", "setup");
    }

    const int layer_idx = h.LayerParamIndex();
    const int W = 64, Hh = 48;
    const Image A = MakeLayer(W, Hh, 0, false), B = MakeLayer(52, 56, 1, false);
    const Image Ahdr = MakeLayer(W, Hh, 0, true), Bhdr = MakeLayer(52, 56, 1, true);
    const Image Ahalf = MakeLayer(W / 2, Hh / 2, 0, false), Bhalf = MakeLayer(26, 28, 1, false);
    // Aux layers (2nd / 3rd layer params): depth-map-like fields.
    const Image C0 = MakeLayer(W, Hh, 2, false), C1 = MakeLayer(58, 52, 3, false);
    const Image C0half = MakeLayer(W / 2, Hh / 2, 2, false), C1half = MakeLayer(29, 26, 3, false);
    const Image A16 = Q16(A), B16 = Q16(B), C016 = Q16(C0), C116 = Q16(C1);
    auto as16 = [&](const Image* p) -> const Image* {
        return p == &A ? &A16 : p == &B ? &B16 : p == &C0 ? &C016 : p == &C1 ? &C116 : p;
    };
    const int M = 16;  // request margin: lets bounds-growers show growth
    const PF_LRect full_req{-M, -M, W + M, Hh + M};

    Stats st;
    Rng rng(0xC0FFEEu ^ (uint32_t)std::strlen(kSlug) * 977u);

    {
        RenderSpec base;
        base.a = &A;
        base.b = layer_idx > 0 ? &B : nullptr;
        base.request = full_req;
        CheckDepthAi(h, gpu, base);  // first: it needs the model's load state untouched (see its comment)
        CheckWipeEdgeMapping();
    }
    if (std::strcmp(kSlug, "gradient_stops") == 0) CheckGradientStopsRender(h, A);
    if (std::strcmp(kSlug, "z_defocus") == 0) CheckZDefocusDepthEdges(h);
    CheckUiRules(h);
    if (std::strcmp(kSlug, "z_defocus") == 0) CheckZDefocusUi(h);

    // ---- pre-render contract on calm parameter sets (see CalmParams)
    for (int mode = 0; mode < 8; ++mode) {
        CalmParams(h, mode);
        const std::string ctx = "calm set " + std::to_string(mode) + " {" + Describe(h) + "}";
        RenderSpec r;
        r.a = &A;
        r.b = layer_idx > 0 ? &B : nullptr;
        r.request = full_req;
        r.depth = Depth::k32;
        r.frame = 3;
        r.pre_render_only = true;
        const RenderResult rr = h.Render(r);
        Check(rr.err == PF_Err_NONE, ("calm pre-render: " + rr.msg).c_str(), ctx);
    }

    for (int set = 0; set <= kRandomSets; ++set) {
        h.ResetParams();
        if (set > 0) Randomize(h, rng, W, Hh);
        // A wipe's Auto Transition would ignore the randomized Progress (and pin these sets near 0% at frame 3): the
        // parity checks run on Progress; Auto Transition has its own checks below (review 2026-11-06).
        if (kAutoParam > 0) h.MutableParam(kAutoParam).u.bd.value = 0;
        const bool with_b = layer_idx > 0 && (set % 3 != 2);
        const std::string ctx0 = "set " + std::to_string(set) + (with_b ? " +B" : "") + " {" +
                                 Describe(h) + "}";
        // A set that chooses the depth AI item compares against the manifest's ai_* tolerances (a network is chaotic at 1e-3).
        const bool ai_set = kAiParam > 0 && (int)h.Param(kAiParam).u.pd.value == kAiItem;
        const double gpu_eps = ai_set ? kAiGpuEps : kGpuEps, gpu_outlier = ai_set ? kAiGpuOutlierFrac : kGpuOutlierFrac;
        const double depth_lsb8 = ai_set ? kAiDepthLsb8 : kDepthLsb8, depth_lsb16 = ai_set ? kAiDepthLsb16 : kDepthLsb16;
        const double depth_outlier = ai_set ? kAiDepthOutlierFrac : kDepthOutlierFrac;
        if (ai_set) ++st.ai_sets;

        RenderSpec s;
        s.a = &A;
        s.b = with_b ? &B : nullptr;
        const bool with_aux = set % 3 != 1;
        s.aux[0] = with_aux && h.AuxLayerParamIndex(0) > 0 ? &C0 : nullptr;
        s.aux[1] = with_aux && h.AuxLayerParamIndex(1) > 0 ? &C1 : nullptr;
        s.request = full_req;
        s.depth = Depth::k32;
        s.frame = 3;
        const RenderResult ref = h.Render(s);
        if (!Check(ref.err == PF_Err_NONE, ("cpu32 render error: " + ref.msg).c_str(), ctx0))
            continue;
        Check(Contains(full_req, ref.result_rect), "result_rect exceeds the request", ctx0);
        Check(Contains(ref.max_result_rect, ref.result_rect), "max_result_rect misses result",
              ctx0);
        Check(NonFinite(ref.img) == 0, "cpu32: %g non-finite/unwritten values", ctx0,
              (double)NonFinite(ref.img));
        Check(h.suites_outstanding == 0, "suite acquire/release imbalance %g", ctx0,
              h.suites_outstanding);

        // ---- GPU parity
        if (gpu) {
            RenderSpec g = s;
            g.gpu = true;
            const RenderResult gr = h.Render(g);
            if (Check(gr.err == PF_Err_NONE, ("gpu render error: " + gr.msg).c_str(), ctx0)) {
                Check(std::memcmp(&gr.result_rect, &ref.result_rect, sizeof(PF_LRect)) == 0,
                      "GPU and CPU result rects differ", ctx0);
                const Diff d = Compare(gr, ref, gpu_eps, false, kGpuRel);
                Track(ai_set ? &st.ai_gpu : &st.gpu, d.max);
                TrackFrac(ai_set ? &st.ai_f_gpu : &st.f_gpu, d);
                Check(d.max <= gpu_eps || OutlierOk(d, gpu_outlier),
                      "gpu vs cpu32: max %.3g over eps (%g values)", ctx0, d.max, (double)d.over);
                Check(d.nonfinite == 0, "gpu: %g non-finite/unwritten values", ctx0,
                      (double)d.nonfinite);
                Check(h.gpu_worlds_outstanding == 0, "GPU scratch worlds leaked: %g", ctx0,
                      h.gpu_worlds_outstanding);
            }
        }

        // ---- ROI == crop (the pad must cover every sample the output needs)
        const PF_LRect rois[2] = {{5, 7, W - 9, Hh - 4}, {W / 3, Hh / 3, W / 3 + 13, Hh / 3 + 11}};
        for (const PF_LRect& roi : rois) {
            RenderSpec r = s;
            r.request = roi;
            const RenderResult rr = h.Render(r);
            if (!Check(rr.err == PF_Err_NONE, ("roi render error: " + rr.msg).c_str(), ctx0))
                continue;
            Check(Contains(roi, rr.result_rect), "roi result_rect exceeds its request", ctx0);
            const Diff d = Compare(rr, ref, kRoiEps, false);
            Track(&st.roi, d.max);
            Check(d.max <= kRoiEps && d.nonfinite == 0,
                  "roi render differs from the full-frame crop: max %.3g (%g values)", ctx0,
                  d.max, (double)d.over);
        }

        // ---- 8 / 16 bpc vs 32f on identical input (8-bit-exact; for 16 bpc
        // the 32f reference re-renders the 16-bit-quantized input)
        for (Depth dp : {Depth::k8, Depth::k16}) {
            const bool is8 = dp == Depth::k8;
            RenderSpec r = s;
            RenderResult ref16;
            if (!is8) {
                r.a = as16(s.a);
                r.b = as16(s.b);
                r.aux[0] = as16(s.aux[0]);
                r.aux[1] = as16(s.aux[1]);
                ref16 = h.Render(r);
                if (!Check(ref16.err == PF_Err_NONE, ("16-bit input cpu32 error: " + ref16.msg).c_str(), ctx0))
                    continue;
            }
            r.depth = dp;
            const RenderResult rr = h.Render(r);
            if (!Check(rr.err == PF_Err_NONE, ("depth render error: " + rr.msg).c_str(), ctx0))
                continue;
            const double tol = is8 ? depth_lsb8 / 255.0 : depth_lsb16 / 32768.0;
            const Diff d = Compare(rr, is8 ? ref : ref16, tol, true);
            Track(is8 ? (ai_set ? &st.ai_d8 : &st.d8) : (ai_set ? &st.ai_d16 : &st.d16), d.max);
            TrackFrac(is8 ? (ai_set ? &st.ai_f_d8 : &st.f_d8) : (ai_set ? &st.ai_f_d16 : &st.f_d16), d);
            Check(OutlierOk(d, depth_outlier),
                  is8 ? "8bpc vs 32f: max %.3g (%g values over tol)"
                      : "16bpc vs 32f: max %.3g (%g values over tol)",
                  ctx0, d.max, (double)d.over);
        }

        // ---- HDR input stays finite
        {
            RenderSpec r = s;
            r.a = &Ahdr;
            r.b = with_b ? &Bhdr : nullptr;
            const RenderResult rr = h.Render(r);
            if (Check(rr.err == PF_Err_NONE, ("hdr render error: " + rr.msg).c_str(), ctx0))
                Check(NonFinite(rr.img) == 0, "hdr cpu32: %g non-finite values", ctx0,
                      (double)NonFinite(rr.img));
            if (gpu) {
                r.gpu = true;
                const RenderResult gr = h.Render(r);
                if (Check(gr.err == PF_Err_NONE, ("hdr gpu render error: " + gr.msg).c_str(),
                          ctx0))
                    Check(NonFinite(gr.img) == 0, "hdr gpu: %g non-finite values", ctx0,
                          (double)NonFinite(gr.img));
            }
        }

        // ---- half resolution: parity + finite
        {
            RenderSpec r = s;
            r.a = &Ahalf;
            r.b = with_b ? &Bhalf : nullptr;
            r.aux[0] = s.aux[0] ? &C0half : nullptr;
            r.aux[1] = s.aux[1] ? &C1half : nullptr;
            r.ds_den = 2;
            r.request = PF_LRect{-M / 2, -M / 2, W / 2 + M / 2, Hh / 2 + M / 2};
            const RenderResult cr = h.Render(r);
            if (Check(cr.err == PF_Err_NONE, ("half-res render error: " + cr.msg).c_str(), ctx0)) {
                Check(NonFinite(cr.img) == 0, "half-res cpu32: %g non-finite values", ctx0,
                      (double)NonFinite(cr.img));
                if (gpu) {
                    r.gpu = true;
                    const RenderResult gr = h.Render(r);
                    if (Check(gr.err == PF_Err_NONE, ("half-res gpu error: " + gr.msg).c_str(),
                              ctx0)) {
                        const Diff d = Compare(gr, cr, gpu_eps, false, kGpuRel);
                        Track(ai_set ? &st.ai_half : &st.half, d.max);
                        Check(d.max <= gpu_eps || OutlierOk(d, gpu_outlier),
                              "half-res gpu vs cpu: max %.3g (%g values over eps)", ctx0, d.max,
                              (double)d.over);
                    }
                }
            }
        }

        // ---- caching honesty: time dependence requires GuidMixIn
        {
            RenderSpec r = s;
            r.frame = 11;
            const RenderResult rr = h.Render(r);
            if (rr.err == PF_Err_NONE) {
                const Diff d = Compare(rr, ref, 0.0, false);
                if (d.max > 0.0) {
                    Check(ref.guid_mixed && rr.guid_mixed,
                          "output changes with frame time but GuidMixIn was not called "
                          "(max %.3g)",
                          ctx0, d.max);
                }
            }
        }

        // ---- transitions: exact endpoints
        // A wipe edge block (manifest `wipe_edge`): Auto Transition is off while Progress is checked (it would ignore
        // Progress), and Direction says which end is which (Wipe On: the Transition To layer at 0%). Then Auto
        // Transition alone: the layer's first frame and its last are the two ends, bit-exact.
        if (kProgressParam > 0) {
            PF_ParamDef& pp = h.MutableParam(kProgressParam);
            const double saved = pp.u.fs_d.value;
            const A_Boolean saved_auto = kAutoParam > 0 ? h.Param(kAutoParam).u.bd.value : 0;
            if (kAutoParam > 0) h.MutableParam(kAutoParam).u.bd.value = 0;
            const bool swapped = kDirParam > 0 && h.Param(kDirParam).u.pd.value == 2;
            // Auto Transition over a trimmed span (the AEGP layer suite's in point / duration): frames 10..39.
            constexpr int kSpanIn = 10, kSpanDur = 30;
            for (int end = 0; end < 2 + (kAutoParam > 0 ? 6 : 0); ++end) {
                const bool by_auto = end >= 2;  // 2 / 3: Auto Transition at the layer's first / last frame
                const bool spanned = end >= 4;  // 4 / 5: ... at the trimmed span's first / last frame
                const bool off_grid = end >= 6; // 6 / 7: ... with the in point 1/3000 s off the frame grid (the snap)
                const bool at_max = (end & 1) != 0;
                if (!by_auto) pp.u.fs_d.value = at_max ? pp.u.fs_d.valid_max : pp.u.fs_d.valid_min;
                if (by_auto) h.MutableParam(kAutoParam).u.bd.value = 1;
                h.layer_span_in = spanned ? kSpanIn : -1;
                h.layer_span_dur = kSpanDur;
                h.layer_span_in_off = off_grid ? 1 : 0;
                for (int use_gpu = 0; use_gpu < (gpu ? 2 : 1); ++use_gpu) {
                    RenderSpec r = s;
                    r.gpu = use_gpu != 0;
                    if (by_auto && !spanned) r.frame = at_max ? h.LayerFrames() - 1 : 0;
                    if (spanned) r.frame = at_max ? kSpanIn + kSpanDur - 1 : kSpanIn;
                    const RenderResult rr = h.Render(r);
                    if (rr.err) continue;
                    const Image* want = (at_max != swapped) ? s.b : s.a;
                    double worst = 0;
                    for (int y = rr.result_rect.top; y < rr.result_rect.bottom; ++y)
                        for (int x = rr.result_rect.left; x < rr.result_rect.right; ++x) {
                            const float* p = rr.img.at(x - rr.result_rect.left,
                                                       y - rr.result_rect.top);
                            const bool inside = want && x >= 0 && y >= 0 && x < want->w &&
                                                y < want->h;
                            for (int c = 0; c < 4; ++c) {
                                const float e = inside ? want->at(x, y)[c] : 0.f;
                                const double err = std::fabs((double)p[c] - e);
                                if (!(err <= worst)) worst = std::isfinite(err) ? err : 1e9;
                            }
                        }
                    static const char* const kWhat[8] = {
                        "progress=min is not bit-exact at its end: max err %.3g",
                        "progress=max is not bit-exact at its end: max err %.3g",
                        "auto transition, first frame, is not bit-exact at its end: max err %.3g",
                        "auto transition, last frame, is not bit-exact at its end: max err %.3g",
                        "auto transition, trimmed span's first frame, is not bit-exact at its end: max err %.3g",
                        "auto transition, trimmed span's last frame, is not bit-exact at its end: max err %.3g",
                        "auto transition, off-grid span's first frame, is not bit-exact at its end: max err %.3g",
                        "auto transition, off-grid span's last frame, is not bit-exact at its end: max err %.3g"};
                    Check(worst == 0.0, kWhat[end], ctx0 + (use_gpu ? " gpu" : " cpu") + (swapped ? " (wipe on)" : ""),
                          worst);
                }
            }
            h.layer_span_in = -1;
            h.layer_span_in_off = 0;
            // The span really is what Auto Transition follows and keys: mid-span is between the ends, the same frame
            // with the whole layer (no span) is a different picture under a different key, another span another key;
            // the whole-layer fallback keys its length (16 more bytes than with Auto Transition off); and with Auto
            // Transition off the effect asks for no AEGP suite at all, even where the host offers them.
            if (kAutoParam > 0) {
                RenderSpec r = s;
                r.frame = kSpanIn + kSpanDur / 2;
                h.MutableParam(kAutoParam).u.bd.value = 0;
                h.layer_span_in = kSpanIn;
                const long asked = h.aegp_acquires;
                const RenderResult off = h.Render(r);
                Check(h.aegp_acquires == asked, "the layer span was queried with Auto Transition off", ctx0);
                h.layer_span_in = -1;
                h.MutableParam(kAutoParam).u.bd.value = 1;
                const RenderResult whole = h.Render(r);
                h.layer_span_in = kSpanIn;
                const RenderResult mid = h.Render(r);
                h.layer_span_dur = kSpanDur + 10;
                const RenderResult mid2 = h.Render(r);
                h.layer_span_dur = kSpanDur;
                RenderSpec rg = r;
                rg.gpu = gpu;
                const RenderResult mid_gpu = gpu ? h.Render(rg) : RenderResult{};
                h.layer_span_in = -1;
                if (!whole.err && !mid.err && !mid2.err && !off.err) {
                    // On the default set only (a random set can make two progresses look alike: a degenerate field).
                    if (set == 0) {
                        const Diff d = Compare(mid, whole, 0.0, false);
                        Check(d.max > 0.0,
                              "auto transition ignores the trimmed span (mid-span frame equals the whole-layer one)", ctx0);
                    }
                    Check(mid.guid != whole.guid, "the trimmed span is not in the cache key", ctx0);
                    Check(mid2.guid != mid.guid, "a different span gives the same cache key", ctx0);
                    Check(whole.guid.size() == off.guid.size() + 16,
                          "the whole-layer fallback does not key the layer's length", ctx0);
                    if (gpu && !mid_gpu.err) {
                        const Diff d = Compare(mid_gpu, mid, gpu_eps, false, kGpuRel);
                        Check(d.max <= gpu_eps || OutlierOk(d, gpu_outlier),
                              "auto transition mid-span gpu vs cpu: max %.3g (%g values over eps)", ctx0, d.max,
                              (double)d.over);
                    }
                }
            }
            pp.u.fs_d.value = saved;
            if (kAutoParam > 0) h.MutableParam(kAutoParam).u.bd.value = saved_auto;
        }
    }

    h.GpuSetdown();
    std::printf("  max err: gpu %.3g (eps %.3g) | roi %.3g | 8bpc %.3g | 16bpc %.3g | "
                "half-res gpu %.3g\n",
                st.gpu, (double)kGpuEps, st.roi, st.d8, st.d16, st.half);
    std::printf("  worst fraction of values over the tolerance: gpu %.3g | 8bpc %.3g | 16bpc %.3g\n", st.f_gpu, st.f_d8, st.f_d16);
    if (st.ai_sets > 0) {
        std::printf("  max err on the %d sets with the depth AI item: gpu %.3g (eps %.3g) | 8bpc %.3g | 16bpc %.3g | half-res gpu %.3g\n",
                    st.ai_sets, st.ai_gpu, (double)kAiGpuEps, st.ai_d8, st.ai_d16, st.ai_half);
        std::printf("  ... worst fraction of values over the AI tolerance: gpu %.3g | 8bpc %.3g | 16bpc %.3g\n", st.ai_f_gpu, st.ai_f_d8,
                    st.ai_f_d16);
    }
    std::printf("%s — %d checks, %d failures%s\n", g_fail ? "FAILED" : "PASSED", g_checks, g_fail,
                gpu ? "" : (kHasGpu ? " (GPU unavailable)" : " (CPU-only effect)"));
    return g_fail ? 1 : 0;
}
