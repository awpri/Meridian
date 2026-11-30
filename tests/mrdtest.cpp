// mrdtest: host-side reference tests for mrd_core (INF-05, first slice).
// No AE, no GPU — this is the CPU ground truth every other path is judged by.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "aegl/ui_rules.h"
#include "depth_scenes.h"
#include "mrd/blend.h"
#include "mrd/blur.h"
#include "mrd/cellavg.h"
#include "mrd/chanblur.h"
#include "mrd/color.h"
#include "mrd/colorops.h"
#include "mrd/colorspace.h"
#include "mrd/convolve.h"
#include "mrd/depth.h"
#include "mrd/depth_net.h"
#include "mrd/dropshadow.h"
#include "mrd/edgetrace.h"
#include "mrd/gather.h"
#include "mrd/glow.h"
#include "mrd/flow.h"
#include "mrd/freelens.h"
#include "mrd/glowfx.h"
#include "mrd/hotspot.h"
#include "mrd/light3d.h"
#include "mrd/looks.h"
#include "mrd/gradient.h"
#include "mrd/gradbar.h"
#include "mrd/gradstops.h"
#include "mrd/gradstops_render.h"
#include "mrd/grain.h"
#include "mrd/image.h"
#include "mrd/infill.h"
#include "mrd/kaleido.h"
#include "mrd/mosaic.h"
#include "mrd/nightsky.h"
#include "mrd/motion.h"
#include "mrd/noise.h"
#include "mrd/pointops.h"
#include "mrd/relief.h"
#include "mrd/sharpen.h"
#include "mrd/stabanalyze.h"
#include "mrd/stabcache.h"
#include "mrd/stabilize.h"
#include "mrd/stabsolve.h"
#include "mrd/texture.h"
#include "mrd/timeops.h"
#include "mrd/transition.h"
#include "mrd/transition_x.h"
#include "mrd/vignette.h"
#include "mrd/warp.h"
#include "mrd/warps.h"
#include "mrd/zapfan.h"
#include "mrd/zcomp.h"

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond)                                                      \
    do {                                                                 \
        ++g_checks;                                                      \
        if (!(cond)) {                                                   \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);  \
            ++g_fails;                                                   \
        }                                                                \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                          \
    do {                                                                               \
        ++g_checks;                                                                    \
        const double va = (a), vb = (b);                                               \
        if (std::fabs(va - vb) > (eps)) {                                              \
            std::printf("FAIL %s:%d  |%s - %s| = %g > %g\n", __FILE__, __LINE__, #a,   \
                        #b, std::fabs(va - vb), (double)(eps));                        \
            ++g_fails;                                                                 \
        }                                                                              \
    } while (0)

namespace {

using mrd::BlurArgs;
using mrd::BlurFilter;
using mrd::EdgeMode;
using mrd::F4;
using mrd::PxF;

struct ImageF {
    std::vector<PxF> px;
    int w, h;
    ImageF(int w_, int h_) : px((size_t)w_ * h_), w(w_), h(h_) {}
    mrd::ConstView<PxF> cview() const { return {px.data(), w, h, (std::ptrdiff_t)(w * sizeof(PxF))}; }
    mrd::View<PxF> view() { return {px.data(), w, h, (std::ptrdiff_t)(w * sizeof(PxF))}; }
    PxF& at(int x, int y) { return px[(size_t)y * w + x]; }
    const PxF& at(int x, int y) const { return px[(size_t)y * w + x]; }
};

void TestTraitsRoundtrip() {
    for (int v : {0, 1, 37, 128, 254, 255}) {
        mrd::Px8 p{(uint8_t)v, (uint8_t)v, (uint8_t)v, (uint8_t)v};
        mrd::Px8 q = mrd::Traits<mrd::Px8>::store(mrd::Traits<mrd::Px8>::load(p));
        CHECK(q.red == p.red && q.alpha == p.alpha);
    }
    for (int v : {0, 1, 16384, 32767, 32768}) {
        mrd::Px16 p{(uint16_t)v, (uint16_t)v, (uint16_t)v, (uint16_t)v};
        mrd::Px16 q = mrd::Traits<mrd::Px16>::store(mrd::Traits<mrd::Px16>::load(p));
        CHECK(q.red == p.red);
    }
    // 32f is a pure passthrough: HDR and negative values must survive untouched.
    PxF p{-0.25f, 3.5f, 1.0f, -2.f};
    PxF q = mrd::Traits<PxF>::store(mrd::Traits<PxF>::load(p));
    CHECK(q.alpha == p.alpha && q.red == p.red && q.green == p.green && q.blue == p.blue);
    // 8/16 store clamps.
    mrd::Px8 c8 = mrd::Traits<mrd::Px8>::store(F4{2.f, -1.f, 0.5f, 1.f});
    CHECK(c8.red == 255 && c8.green == 0 && c8.alpha == 255);
}

void TestSupportRadius() {
    CHECK(mrd::BlurSupportRadius(0.f, BlurFilter::Gauss) == 0);
    CHECK(mrd::BlurSupportRadius(10.f, BlurFilter::Gauss) == 15);   // ceil(1.5w)
    CHECK(mrd::BlurSupportRadius(10.f, BlurFilter::Box) == 5);      // ceil(0.5w)
    CHECK(mrd::BlurSupportRadius(1e9f, BlurFilter::Gauss) == mrd::kMaxRadius);
}

void TestZeroWidthIsCopy() {
    ImageF src(9, 7);
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> d(-1.f, 2.f);
    for (auto& p : src.px) p = {d(rng), d(rng), d(rng), d(rng)};

    ImageF dst(9, 7);
    BlurArgs args;  // widths 0
    mrd::BlurRender(src.cview(), dst.view(), args);
    for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 9; ++x) {
            CHECK(dst.at(x, y).red == src.at(x, y).red);
            CHECK(dst.at(x, y).alpha == src.at(x, y).alpha);
        }
}

void TestConstantPreserved() {
    // Hold Frame clamps color AND alpha, so a constant image stays constant
    // even when taps land outside (this was Repeat's behavior pre-2026-07-08).
    for (BlurFilter f : {BlurFilter::Gauss, BlurFilter::Tri, BlurFilter::Box}) {
        ImageF src(20, 16);
        for (auto& p : src.px) p = {1.f, 0.25f, 0.5f, 0.75f};
        ImageF dst(20, 16);
        BlurArgs args;
        args.width_x = args.width_y = 12.3f;
        args.filter = f;
        args.edge = EdgeMode::HoldFrame;
        mrd::BlurRender(src.cview(), dst.view(), args);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 20; ++x) {
                CHECK_NEAR(dst.at(x, y).red, 0.25f, 1e-5);
                CHECK_NEAR(dst.at(x, y).alpha, 1.f, 1e-5);
            }
    }
}

void TestImpulseSymmetricNormalized() {
    ImageF src(65, 1);
    for (auto& p : src.px) p = {0.f, 0.f, 0.f, 0.f};
    src.at(32, 0) = {1.f, 1.f, 1.f, 1.f};

    ImageF dst(65, 1);
    BlurArgs args;
    args.width_x = 8.f;
    args.width_y = 0.f;
    args.edge = EdgeMode::Transparent;
    mrd::BlurRender(src.cview(), dst.view(), args);

    double sum = 0;
    for (int x = 0; x < 65; ++x) sum += dst.at(x, 0).red;
    CHECK_NEAR(sum, 1.0, 1e-4);                         // unity gain
    for (int k = 1; k <= 12; ++k) {
        CHECK_NEAR(dst.at(32 - k, 0).red, dst.at(32 + k, 0).red, 1e-6);   // symmetry
        CHECK(dst.at(32 - k + 1, 0).red >= dst.at(32 - k, 0).red);        // monotone decay
    }
}

void TestTransparentEdgesDarken() {
    ImageF src(60, 60);
    for (auto& p : src.px) p = {1.f, 1.f, 1.f, 1.f};
    ImageF dst(60, 60);
    BlurArgs args;
    args.width_x = args.width_y = 8.f;   // radius 12: center taps stay inside a 60x60
    args.edge = EdgeMode::Transparent;
    mrd::BlurRender(src.cview(), dst.view(), args);
    CHECK(dst.at(0, 0).red < 0.6f);          // corners fade
    CHECK(dst.at(0, 0).alpha < 0.6f);
    CHECK_NEAR(dst.at(30, 30).red, 1.f, 1e-4);  // center fully covered by taps
}

// Separable H-then-V with per-axis normalized weights equals the 2D product
// kernel (with matching per-axis edge policy). Brute-force the product form.
void TestSeparabilityAgainst2D() {
    const int W = 24, H = 20;
    ImageF src(W, H);
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> d(0.f, 1.f);
    for (auto& p : src.px) p = {d(rng), d(rng), d(rng), d(rng)};

    const float wx = 5.f, wy = 7.f;
    const BlurFilter f = BlurFilter::Gauss;
    const int rx = mrd::BlurSupportRadius(wx, f), ry = mrd::BlurSupportRadius(wy, f);

    ImageF dst(W, H);
    BlurArgs args;
    args.width_x = wx;
    args.width_y = wy;
    args.edge = EdgeMode::Repeat;
    mrd::BlurRender(src.cview(), dst.view(), args);

    double sx = 0, sy = 0;
    for (int k = -rx; k <= rx; ++k) sx += mrd::BlurWeight(k, wx, f);
    for (int k = -ry; k <= ry; ++k) sy += mrd::BlurWeight(k, wy, f);

    auto clampi = [](int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); };
    for (int y = 0; y < H; y += 3) {
        for (int x = 0; x < W; x += 3) {
            double acc = 0;
            for (int ky = -ry; ky <= ry; ++ky)
                for (int kx = -rx; kx <= rx; ++kx) {
                    const double w = mrd::BlurWeight(kx, wx, f) / sx * mrd::BlurWeight(ky, wy, f) / sy;
                    acc += w * src.at(clampi(x + kx, 0, W - 1), clampi(y + ky, 0, H - 1)).green;
                }
            CHECK_NEAR(dst.at(x, y).green, acc, 1e-4);
        }
    }
}

// The offset contract used by SmartFX rects: blurring a sub-window with
// origin (ox,oy) must equal the corresponding crop of the full-frame blur.
void TestOffsetWindowEqualsCrop() {
    const int W = 30, H = 30;
    ImageF src(W, H);
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> d(0.f, 1.f);
    for (auto& p : src.px) p = {d(rng), d(rng), d(rng), d(rng)};

    BlurArgs args;
    args.width_x = 6.f;
    args.width_y = 4.f;
    args.edge = EdgeMode::Repeat;

    ImageF full(W, H);
    mrd::BlurRender(src.cview(), full.view(), args);

    ImageF window(12, 10);
    BlurArgs wargs = args;
    wargs.origin_x = 5;
    wargs.origin_y = 7;
    mrd::BlurRender(src.cview(), window.view(), wargs);

    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 12; ++x)
            CHECK_NEAR(window.at(x, y).blue, full.at(x + 5, y + 7).blue, 1e-6);
}

void Test16bpcWhiteStable() {
    std::vector<mrd::Px16> buf((size_t)12 * 10, mrd::Px16{32768, 32768, 32768, 32768});
    mrd::ConstView<mrd::Px16> src{buf.data(), 12, 10, (std::ptrdiff_t)(12 * sizeof(mrd::Px16))};
    std::vector<mrd::Px16> out((size_t)12 * 10);
    mrd::View<mrd::Px16> dst{out.data(), 12, 10, (std::ptrdiff_t)(12 * sizeof(mrd::Px16))};
    BlurArgs args;
    args.width_x = args.width_y = 9.f;
    args.edge = EdgeMode::HoldFrame;
    mrd::BlurRender(src, dst, args);
    for (auto& p : out) {
        CHECK(p.red == 32768);   // AE 16bpc white is 32768, and it must not drift
        CHECK(p.alpha == 32768);
    }
}

// The 2026-07-08 edge contract, v2 (owner retest feedback): with Repeat, the
// frame stays FULLY OPAQUE up to and including its original border — no inward
// fade at all — and the smear extends beyond the border, fading gradually to
// ~0 across the blur radius, without darkening. (v1 centered the fade on the
// border, which read like Transparent — that regression is pinned here.)
void TestRepeatSpreadsAndFades() {
    const int W = 40, H = 30;
    ImageF src(W, H);
    for (auto& p : src.px) p = {1.f, 1.f, 1.f, 1.f};

    const float width = 8.f;
    const int r = mrd::BlurSupportRadius(width, BlurFilter::Gauss);  // 12

    // Output geometry AE would request once expansion is enabled: layer + apron.
    ImageF dst(W + 2 * r, H + 2 * r);
    BlurArgs args;
    args.width_x = args.width_y = width;
    args.edge = EdgeMode::Repeat;
    args.origin_x = -r;
    args.origin_y = -r;
    mrd::BlurRender(src.cview(), dst.view(), args);

    auto at_src = [&](int sx, int sy) -> const PxF& { return dst.at(sx + r, sy + r); };

    // Deep interior: fully covered, untouched.
    CHECK_NEAR(at_src(W / 2, H / 2).alpha, 1.f, 1e-4);
    CHECK_NEAR(at_src(W / 2, H / 2).red, 1.f, 1e-4);

    // EVERY pixel inside the original frame stays fully opaque — the fade must
    // not start before the border (the v1 bug). Includes edges and corners.
    for (int sy = 0; sy < H; ++sy)
        for (int sx = 0; sx < W; ++sx)
            if (at_src(sx, sy).alpha < 0.999f) {
                CHECK(at_src(sx, sy).alpha >= 0.999f);
                sy = H;  // report once, not W*H times
                break;
            }

    // Just outside the border the smear is strong (well above half), i.e. it
    // reads as the frame EXPANDING, not dissolving.
    CHECK(at_src(W - 1 + 1, H / 2).alpha > 0.6f);

    // Color does NOT darken while fading: smeared RGB stays the border color.
    CHECK_NEAR(at_src(W - 1 + 6, H / 2).red, 1.f, 1e-4);

    // Monotone falloff outward along the middle row, from 1 at the border to
    // ~0 at +r.
    float prev = at_src(W - 1, H / 2).alpha;
    CHECK(prev >= 0.999f);
    for (int d = 1; d <= r; ++d) {
        const float a = at_src(W - 1 + d, H / 2).alpha;
        CHECK(a <= prev + 1e-6f);
        prev = a;
    }
    CHECK(prev < 0.02f);  // outermost produced pixel is nearly transparent

    // Corners: still opaque ON the corner, fading along the diagonal outside.
    CHECK(at_src(W - 1, H - 1).alpha >= 0.999f);
    CHECK(at_src(W - 1 + 4, H - 1 + 4).alpha < at_src(W - 1 + 1, H - 1 + 1).alpha);
}

// ---------------------------------------------------------------- sharpen

void TestSharpenIdentityAndConstant() {
    const int W = 24, H = 18;
    ImageF src(W, H);
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> d(0.f, 1.f);
    for (auto& p : src.px) p = {d(rng), d(rng), d(rng), d(rng)};

    // amount 0 => exact identity.
    ImageF dst(W, H);
    mrd::SharpenArgs args;
    args.amount = 0.f;
    args.width_x = args.width_y = 6.f;
    mrd::SharpenRender(src.cview(), dst.view(), args);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            CHECK(dst.at(x, y).red == src.at(x, y).red);
            CHECK(dst.at(x, y).alpha == src.at(x, y).alpha);
        }

    // Constant image => unchanged at any amount (mask is exactly zero).
    ImageF flat(W, H);
    for (auto& p : flat.px) p = {1.f, 0.6f, 0.3f, 0.9f};
    ImageF flat_out(W, H);
    args.amount = 2.5f;
    mrd::SharpenRender(flat.cview(), flat_out.view(), args);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            CHECK_NEAR(flat_out.at(x, y).green, 0.3f, 1e-5);
            CHECK_NEAR(flat_out.at(x, y).alpha, 1.f, 1e-5);
        }
}

void TestSharpenOvershootsAtEdge() {
    // Vertical step edge 0.25 -> 0.75: unsharp must darken the low side and
    // brighten the high side next to the edge (the classic halo), and leave
    // alpha untouched.
    const int W = 32, H = 8;
    ImageF src(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = x < 16 ? 0.25f : 0.75f;
            src.at(x, y) = {0.8f, v, v, v};
        }

    ImageF dst(W, H);
    mrd::SharpenArgs args;
    args.amount = 1.f;
    args.width_x = args.width_y = 4.f;
    mrd::SharpenRender(src.cview(), dst.view(), args);

    CHECK(dst.at(15, 4).red < 0.25f - 1e-3f);   // undershoot on the dark side
    CHECK(dst.at(16, 4).red > 0.75f + 1e-3f);   // overshoot on the bright side
    CHECK_NEAR(dst.at(2, 4).red, 0.25f, 1e-3);  // far from the edge: unchanged
    CHECK_NEAR(dst.at(29, 4).red, 0.75f, 1e-3);
    for (int x = 0; x < W; ++x) CHECK(dst.at(x, 4).alpha == 0.8f);  // alpha exact
}

void TestSharpenWindowEqualsCrop() {
    const int W = 30, H = 24;
    ImageF src(W, H);
    std::mt19937 rng(19);
    std::uniform_real_distribution<float> d(0.f, 1.f);
    for (auto& p : src.px) p = {d(rng), d(rng), d(rng), d(rng)};

    mrd::SharpenArgs args;
    args.amount = 0.8f;
    args.width_x = 5.f;
    args.width_y = 3.f;

    ImageF full(W, H);
    mrd::SharpenRender(src.cview(), full.view(), args);

    ImageF window(10, 8);
    mrd::SharpenArgs wargs = args;
    wargs.origin_x = 6;
    wargs.origin_y = 9;
    mrd::SharpenRender(src.cview(), window.view(), wargs);

    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 10; ++x)
            CHECK_NEAR(window.at(x, y).blue, full.at(x + 6, y + 9).blue, 1e-6);
}

// ---------------------------------------------------------------- threshold

void TestThreshold() {
    const int W = 8, H = 4;
    ImageF src(W, H);
    // Column x carries luma x/8 in gray (r=g=b), varying alpha.
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = (float)x / 8.f;
            src.at(x, y) = {0.25f + 0.1f * (float)y, v, v, v};
        }

    // Hard step at 0.5: gray v == luma v (weights sum to 1).
    ImageF dst(W, H);
    mrd::ThresholdArgs args;
    args.level = 0.5f;
    mrd::ThresholdRender(src.cview(), dst.view(), args);
    for (int x = 0; x < W; ++x) {
        const float expect = ((float)x / 8.f) >= 0.5f ? 1.f : 0.f;
        CHECK_NEAR(dst.at(x, 1).red, expect, 1e-6);
        CHECK(dst.at(x, 1).alpha == src.at(x, 1).alpha);  // alpha untouched
    }

    // Softness: value AT the level is exactly 0.5; ramp is monotone.
    args.softness = 0.2f;
    ImageF soft(W, H);
    mrd::ThresholdRender(src.cview(), soft.view(), args);
    CHECK_NEAR(soft.at(4, 0).red, 0.5f, 1e-6);  // luma 0.5 == level
    for (int x = 1; x < W; ++x) CHECK(soft.at(x, 0).red >= soft.at(x - 1, 0).red);

    // Invert flips.
    args.invert = true;
    ImageF inv(W, H);
    mrd::ThresholdRender(src.cview(), inv.view(), args);
    for (int x = 0; x < W; ++x) CHECK_NEAR(inv.at(x, 2).red, 1.f - soft.at(x, 2).red, 1e-6);

    // HDR luma far above 1 lands hard white, no NaN.
    ImageF hdr(2, 1);
    hdr.at(0, 0) = {1.f, 40.f, 40.f, 40.f};
    hdr.at(1, 0) = {1.f, -5.f, -5.f, -5.f};
    ImageF hdr_out(2, 1);
    args.invert = false;
    mrd::ThresholdRender(hdr.cview(), hdr_out.view(), args);
    CHECK(hdr_out.at(0, 0).red == 1.f);
    CHECK(hdr_out.at(1, 0).red == 0.f);

    // 16bpc: black/white land exactly on 0 / 32768.
    std::vector<mrd::Px16> s16 = {{32768, 0, 0, 0}, {32768, 32768, 32768, 32768}};
    std::vector<mrd::Px16> d16(2);
    mrd::ConstView<mrd::Px16> sv{s16.data(), 2, 1, (std::ptrdiff_t)(2 * sizeof(mrd::Px16))};
    mrd::View<mrd::Px16> dv{d16.data(), 2, 1, (std::ptrdiff_t)(2 * sizeof(mrd::Px16))};
    mrd::ThresholdArgs a16;
    mrd::ThresholdRender(sv, dv, a16);
    CHECK(d16[0].red == 0 && d16[1].red == 32768);
    CHECK(d16[0].alpha == 32768);
}

// ---------------------------------------------------------------- color tune

void TestColorTune() {
    const int W = 12, H = 6;
    ImageF src(W, H);
    std::mt19937 rng(23);
    std::uniform_real_distribution<float> d(0.f, 1.f);
    for (auto& p : src.px) p = {d(rng), d(rng), d(rng), d(rng)};

    // Neutral params == exact identity (within float noise of the round trip).
    ImageF dst(W, H);
    mrd::ColorTuneRender(src.cview(), dst.view(), mrd::MakeColorTune(0.f, 1.f, 0.f, 1.f));
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            CHECK_NEAR(dst.at(x, y).red, src.at(x, y).red, 1e-5);
            CHECK_NEAR(dst.at(x, y).green, src.at(x, y).green, 1e-5);
            CHECK_NEAR(dst.at(x, y).blue, src.at(x, y).blue, 1e-5);
            CHECK(dst.at(x, y).alpha == src.at(x, y).alpha);
        }

    // Saturation 0 => monochrome (R == G == B == Y), luma preserved.
    ImageF mono(W, H);
    mrd::ColorTuneRender(src.cview(), mono.view(), mrd::MakeColorTune(0.f, 0.f, 0.f, 1.f));
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const PxF& m = mono.at(x, y);
            CHECK_NEAR(m.red, m.green, 1e-5);
            CHECK_NEAR(m.green, m.blue, 1e-5);
            const F4 s = mrd::Traits<PxF>::load(src.at(x, y));
            CHECK_NEAR(m.red, mrd::Luma709(s), 1e-5);
        }

    // Contrast leaves middle gray fixed and expands around it.
    ImageF gray(3, 1);
    gray.at(0, 0) = {1.f, 0.5f, 0.5f, 0.5f};
    gray.at(1, 0) = {1.f, 0.3f, 0.3f, 0.3f};
    gray.at(2, 0) = {1.f, 0.8f, 0.8f, 0.8f};
    ImageF gout(3, 1);
    mrd::ColorTuneRender(gray.cview(), gout.view(), mrd::MakeColorTune(0.f, 1.f, 0.f, 2.f));
    CHECK_NEAR(gout.at(0, 0).green, 0.5f, 1e-5);
    CHECK_NEAR(gout.at(1, 0).green, 0.1f, 1e-5);   // 0.5 + (0.3-0.5)*2
    CHECK_NEAR(gout.at(2, 0).green, 1.1f, 1e-5);   // HDR: no clamp in float

    // Brightness is a pure luma shift on grays.
    ImageF bout(3, 1);
    mrd::ColorTuneRender(gray.cview(), bout.view(), mrd::MakeColorTune(0.f, 1.f, 0.25f, 1.f));
    CHECK_NEAR(bout.at(1, 0).green, 0.55f, 1e-5);

    // Hue +120 three times returns home (rotation composes to 360).
    ImageF h1(W, H), h2(W, H), h3(W, H);
    mrd::ColorTuneRender(src.cview(), h1.view(), mrd::MakeColorTune(120.f, 1.f, 0.f, 1.f));
    mrd::ColorTuneRender(h1.cview(), h2.view(), mrd::MakeColorTune(120.f, 1.f, 0.f, 1.f));
    mrd::ColorTuneRender(h2.cview(), h3.view(), mrd::MakeColorTune(120.f, 1.f, 0.f, 1.f));
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            CHECK_NEAR(h3.at(x, y).red, src.at(x, y).red, 1e-4);
            CHECK_NEAR(h3.at(x, y).blue, src.at(x, y).blue, 1e-4);
        }
}

// ---------------------------------------------------------------- glow

void TestGlow() {
    const int W = 30, H = 20;
    const float width = 5.f;
    const int r = mrd::BlurSupportRadius(width, BlurFilter::Gauss);

    // Dark image with one bright block near the right edge.
    ImageF src(W, H);
    for (auto& p : src.px) p = {1.f, 0.1f, 0.1f, 0.1f};
    for (int y = 8; y < 12; ++y)
        for (int x = W - 4; x < W; ++x) src.at(x, y) = {1.f, 1.f, 1.f, 1.f};

    // No highlights above threshold 1.0 (LDR input) => Add-mode output == src.
    ImageF ident(W, H);
    mrd::GlowArgs id_args;
    id_args.threshold = 1.f;
    id_args.width_x = id_args.width_y = width;
    id_args.intensity = 2.f;
    mrd::GlowRender(src.cview(), ident.view(), id_args);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            CHECK_NEAR(ident.at(x, y).red, src.at(x, y).red, 1e-5);
            CHECK_NEAR(ident.at(x, y).alpha, src.at(x, y).alpha, 1e-5);
        }

    // Real glow over an EXPANDED output (origin -r): the core-level
    // bounds-growing contract.
    ImageF dst(W + 2 * r, H + 2 * r);
    mrd::GlowArgs args;
    args.threshold = 0.5f;
    args.width_x = args.width_y = width;
    args.intensity = 1.5f;
    args.origin_x = -r;
    args.origin_y = -r;
    mrd::GlowRender(src.cview(), dst.view(), args);
    auto at_src = [&](int sx, int sy) -> const PxF& { return dst.at(sx + r, sy + r); };

    // Inside near the block: brighter than the source (Add mode adds light).
    CHECK(at_src(W - 5, 10).red > src.at(W - 5, 10).red + 0.01f);
    // Interior alpha stays 1.
    CHECK_NEAR(at_src(W - 5, 10).alpha, 1.f, 1e-5);
    // BEYOND the right edge, next to the block: glow exists on its own.
    CHECK(at_src(W + 2, 10).alpha > 0.05f);
    CHECK(at_src(W + 2, 10).red > 0.5f);   // glow color, not darkness
    // Far corner beyond the edge: nothing.
    CHECK_NEAR(at_src(W + r - 1, 0).alpha, 0.f, 1e-3);
    // Dark regions far from the block: unchanged.
    CHECK_NEAR(at_src(3, 3).red, 0.1f, 1e-4);

    // Screen never exceeds Add for the same LDR input.
    ImageF scr(W + 2 * r, H + 2 * r);
    mrd::GlowArgs sargs = args;
    sargs.mode = mrd::GlowMode::Screen;
    mrd::GlowRender(src.cview(), scr.view(), sargs);
    for (int y = 0; y < H; y += 2)
        for (int x = 0; x < W; x += 2)
            CHECK(scr.at(x + r, y + r).red <= dst.at(x + r, y + r).red + 1e-5f);
}

// ---------------------------------------------------------------- drop shadow

void TestDropShadow() {
    const int W = 20, H = 14;
    const int dx = 5, dy = 3;

    // Transparent field with an opaque colored block near the bottom-right, so
    // the shadow lands beyond the layer bounds.
    ImageF src(W, H);
    for (auto& p : src.px) p = {0.f, 0.f, 0.f, 0.f};
    for (int y = 8; y < 12; ++y)
        for (int x = 14; x < 18; ++x) src.at(x, y) = {1.f, 0.9f, 0.2f, 0.1f};

    // Hard shadow (softness 0) on an expanded output.
    const int px = dx, py = dy;
    ImageF dst(W + 2 * px, H + 2 * py);
    mrd::DropShadowArgs args;
    args.offset_x = dx;
    args.offset_y = dy;
    args.softness_x = args.softness_y = 0.f;
    args.opacity = 0.8f;
    args.origin_x = -px;
    args.origin_y = -py;
    mrd::DropShadowRender(src.cview(), dst.view(), args);
    auto at_src = [&](int sx, int sy) -> const PxF& { return dst.at(sx + px, sy + py); };

    // Inside the opaque block: source wins, shadow invisible behind it.
    CHECK(at_src(15, 9).alpha == 1.f);
    CHECK_NEAR(at_src(15, 9).red, 0.9f, 1e-5);
    // Shadow where the shifted block lands on empty ground (still inside frame).
    CHECK_NEAR(at_src(19, 12).alpha, 0.8f, 1e-5);   // (14..18)+5 covers x=19
    CHECK_NEAR(at_src(19, 12).red, 0.f, 1e-6);      // black
    // Shadow BEYOND the layer bounds (x >= W): bounds-growing contract.
    CHECK_NEAR(at_src(W + 1, 12).alpha, 0.8f, 1e-5);
    // Far corner: nothing.
    CHECK_NEAR(at_src(1, 1).alpha, 0.f, 1e-6);

    // Shadow Only: black everywhere, alpha = shifted matte * opacity.
    ImageF only(W + 2 * px, H + 2 * py);
    mrd::DropShadowArgs oargs = args;
    oargs.shadow_only = true;
    mrd::DropShadowRender(src.cview(), only.view(), oargs);
    CHECK_NEAR(only.at(15 + dx + px, 9 + dy + py).alpha, 0.8f, 1e-5);
    CHECK(only.at(15 + dx + px, 9 + dy + py).red == 0.f);
    // At the block's own position the shadow source (5,3 up-left) is empty
    // ground, so shadow-only is transparent there — the source is NOT drawn.
    CHECK_NEAR(only.at(15 + px, 9 + py).alpha, 0.f, 1e-6);

    // Softness spreads the shadow edge monotonically.
    mrd::DropShadowArgs sargs = args;
    sargs.softness_x = sargs.softness_y = 4.f;
    const int r = mrd::BlurSupportRadius(4.f, mrd::BlurFilter::Gauss);
    ImageF soft(W + 2 * (dx + r), H + 2 * (dy + r));
    sargs.origin_x = -(dx + r);
    sargs.origin_y = -(dy + r);
    mrd::DropShadowRender(src.cview(), soft.view(), sargs);
    auto soft_at = [&](int sx, int sy) -> const PxF& {
        return soft.at(sx + dx + r, sy + dy + r);
    };
    float prev = soft_at(21, 12).alpha;  // center-ish of shadow
    for (int d = 1; d <= 4; ++d) {
        const float a = soft_at(21 + d, 12).alpha;
        CHECK(a <= prev + 1e-6f);
        prev = a;
    }
}

// ---------------------------------------------------------------- vignette

void TestVignette() {
    const int W = 36, H = 24;
    ImageF src(W, H);
    for (auto& p : src.px) p = {0.7f, 0.8f, 0.6f, 0.4f};

    mrd::VignetteArgs args = mrd::MakeVignette((float)W, (float)H, 1.f, 0.5f, 0.6f, 0.f);

    ImageF dst(W, H);
    mrd::VignetteRender(src.cview(), dst.view(), args);

    // Center untouched; corners substantially darkened; alpha untouched.
    CHECK_NEAR(dst.at(W / 2, H / 2).red, 0.8f, 1e-5);
    CHECK(dst.at(0, 0).red < 0.8f * 0.45f);
    CHECK(dst.at(W - 1, H - 1).red < 0.8f * 0.45f);
    CHECK(dst.at(0, 0).alpha == 0.7f);

    // Monotone darkening along the diagonal from center to corner.
    float prev = dst.at(W / 2, H / 2).red;
    for (int i = 1; i <= 11; ++i) {
        const float v = dst.at(W / 2 - i, H / 2 - i).red;
        CHECK(v <= prev + 1e-6f);
        prev = v;
    }

    // Amount 0 => identity.
    mrd::VignetteArgs zero = mrd::MakeVignette((float)W, (float)H, 1.f, 0.5f, 0.f, 0.f);
    ImageF ident(W, H);
    mrd::VignetteRender(src.cview(), ident.view(), zero);
    for (int y = 0; y < H; y += 3)
        for (int x = 0; x < W; x += 3) CHECK(ident.at(x, y).red == src.at(x, y).red);

    // Roundness +1 => circular contour: on this 3:2 frame, two points at equal
    // PIXEL distance from center darken equally (they don't at roundness 0).
    mrd::VignetteArgs circ = mrd::MakeVignette((float)W, (float)H, 1.f, 0.9f, 0.6f, 1.f);
    ImageF cout_(W, H);
    mrd::VignetteRender(src.cview(), cout_.view(), circ);
    const float right10 = cout_.at(W / 2 + 10, H / 2).red;
    const float down10 = cout_.at(W / 2, H / 2 + 10).red;
    CHECK_NEAR(right10, down10, 1e-5);
    const float e_right10 = dst.at(W / 2 + 10, H / 2).red;   // ellipse (roundness 0)
    const float e_down10 = dst.at(W / 2, H / 2 + 10).red;
    CHECK(std::fabs(e_right10 - e_down10) > 1e-3f);          // ...which is NOT circular

    // Roundness -1 => boxier: edge midpoints darken more than the ellipse
    // (contours hug the frame), while corners stay anchored near full falloff.
    mrd::VignetteArgs boxy = mrd::MakeVignette((float)W, (float)H, 1.f, 0.5f, 0.6f, -1.f);
    ImageF bout_(W, H);
    mrd::VignetteRender(src.cview(), bout_.view(), boxy);
    CHECK(bout_.at(W - 1, H / 2).red < dst.at(W - 1, H / 2).red - 1e-3f);
    CHECK(bout_.at(W - 1, H - 1).red < 0.8f * 0.45f);        // corner still dark

    // Frame-relative field: a rendered sub-window equals the crop of the full
    // frame (ROI correctness — the reason Recipe carries ref dims).
    ImageF window(12, 9);
    mrd::VignetteArgs wargs = args;
    wargs.layer_x0 = 7.f;
    wargs.layer_y0 = 5.f;
    wargs.origin_x = 7;
    wargs.origin_y = 5;
    mrd::VignetteRender(src.cview(), window.view(), wargs);
    for (int y = 0; y < 9; ++y)
        for (int x = 0; x < 12; ++x)
            CHECK_NEAR(window.at(x, y).green, dst.at(x + 7, y + 5).green, 1e-6);
}

// ---------------------------------------------------------------- film grain

void TestFilmGrain() {
    const int W = 96, H = 96;
    ImageF src(W, H);
    for (auto& p : src.px) p = {0.8f, 0.5f, 0.5f, 0.5f};

    mrd::GrainArgs args;
    args.amount = 0.5f;
    args.size = 1.f;
    args.salt = 42;
    args.mono = true;

    // Deterministic: two runs are bit-identical.
    ImageF a(W, H), b(W, H);
    mrd::GrainRender(src.cview(), a.view(), args);
    mrd::GrainRender(src.cview(), b.view(), args);
    for (int y = 0; y < H; y += 5)
        for (int x = 0; x < W; x += 5) CHECK(a.at(x, y).red == b.at(x, y).red);

    // Zero-mean: the average stays at the source value.
    double mean = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) mean += a.at(x, y).green;
    mean /= (double)W * H;
    CHECK_NEAR(mean, 0.5, 0.01);

    // Grain actually does something, alpha never touched, mono means R==G==B deltas.
    bool any = false;
    for (int y = 0; y < H && !any; ++y)
        for (int x = 0; x < W; ++x)
            if (std::fabs(a.at(x, y).red - 0.5f) > 0.05f) { any = true; break; }
    CHECK(any);
    for (int y = 0; y < H; y += 7)
        for (int x = 0; x < W; x += 7) {
            CHECK(a.at(x, y).alpha == 0.8f);
            CHECK(a.at(x, y).red == a.at(x, y).green);
            CHECK(a.at(x, y).green == a.at(x, y).blue);
        }

    // Different salt (frame/seed) => different pattern.
    mrd::GrainArgs args2 = args;
    args2.salt = 43;
    ImageF c(W, H);
    mrd::GrainRender(src.cview(), c.view(), args2);
    int diffs = 0;
    for (int y = 0; y < H; y += 3)
        for (int x = 0; x < W; x += 3)
            if (a.at(x, y).red != c.at(x, y).red) ++diffs;
    CHECK(diffs > 200);

    // Color mode decorrelates channels.
    mrd::GrainArgs cargs = args;
    cargs.mono = false;
    ImageF col(W, H);
    mrd::GrainRender(src.cview(), col.view(), cargs);
    int chan_diffs = 0;
    for (int y = 0; y < H; y += 3)
        for (int x = 0; x < W; x += 3)
            if (col.at(x, y).red != col.at(x, y).green) ++chan_diffs;
    CHECK(chan_diffs > 200);

    // Amount 0 => exact identity.
    mrd::GrainArgs zero = args;
    zero.amount = 0.f;
    ImageF ident(W, H);
    mrd::GrainRender(src.cview(), ident.view(), zero);
    for (int y = 0; y < H; y += 9)
        for (int x = 0; x < W; x += 9) CHECK(ident.at(x, y).red == 0.5f);

    // Frame-stable pattern: an ROI window equals the crop of the full frame.
    ImageF window(16, 12);
    mrd::GrainArgs wargs = args;
    wargs.layer_x0 = 20.f;
    wargs.layer_y0 = 30.f;
    wargs.origin_x = 20;
    wargs.origin_y = 30;
    mrd::GrainRender(src.cview(), window.view(), wargs);
    // Full frame at layer origin 0 -> compare against `a`.
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 16; ++x)
            CHECK(window.at(x, y).red == a.at(x + 20, y + 30).red);

    // Size > 1 is deterministic, differs from size 1, and is smoother
    // (bilinear cells => bounded neighbor deltas).
    mrd::GrainArgs big = args;
    big.size = 3.f;
    ImageF s3(W, H), s3b(W, H);
    mrd::GrainRender(src.cview(), s3.view(), big);
    mrd::GrainRender(src.cview(), s3b.view(), big);
    int big_vs_small = 0;
    float max_step_big = 0.f, max_step_small = 0.f;
    for (int y = 0; y < H; y += 2)
        for (int x = 1; x < W; x += 2) {
            CHECK(s3.at(x, y).red == s3b.at(x, y).red);
            if (s3.at(x, y).red != a.at(x, y).red) ++big_vs_small;
            max_step_big = std::max(max_step_big,
                                    std::fabs(s3.at(x, y).red - s3.at(x - 1, y).red));
            max_step_small = std::max(max_step_small,
                                      std::fabs(a.at(x, y).red - a.at(x - 1, y).red));
        }
    CHECK(big_vs_small > 200);
    CHECK(max_step_big < max_step_small);
}

// ---------------------------------------------------------------- radial gradient

void TestRadialGradient() {
    const int W = 40, H = 30;
    ImageF src(W, H);
    for (auto& p : src.px) p = {0.5f, 0.3f, 0.6f, 0.9f};

    mrd::RadialGradientArgs args;
    args.cx = 20.f;
    args.cy = 15.f;
    args.inv_radius = 1.f / 10.f;
    args.inner[0] = 1.f; args.inner[1] = 0.8f; args.inner[2] = 0.2f;
    args.outer[0] = 0.f; args.outer[1] = 0.1f; args.outer[2] = 0.9f;
    args.blend = 1.f;

    ImageF dst(W, H);
    mrd::GradientRadialRender(src.cview(), dst.view(), args);

    // Center == inner color, opaque; beyond the radius == outer color.
    CHECK_NEAR(dst.at(20, 15).red, 1.f, 2e-2);      // pixel center is 0.5 off exact center
    CHECK_NEAR(dst.at(20, 15).alpha, 1.f, 1e-6);
    CHECK_NEAR(dst.at(39, 15).red, 0.f, 1e-6);      // 19px away >> radius 10
    CHECK_NEAR(dst.at(39, 15).blue, 0.9f, 1e-6);

    // Monotone red falloff along +x from center.
    float prev = dst.at(20, 15).red;
    for (int d = 1; d <= 12; ++d) {
        const float v = dst.at(20 + d, 15).red;
        CHECK(v <= prev + 1e-6f);
        prev = v;
    }

    // Smooth vs Linear differ mid-falloff but agree at the ends.
    mrd::RadialGradientArgs lin = args;
    lin.falloff = mrd::GradientFalloff::Linear;
    ImageF ldst(W, H);
    mrd::GradientRadialRender(src.cview(), ldst.view(), lin);
    CHECK(std::fabs(ldst.at(25, 15).red - dst.at(25, 15).red) > 1e-3f);  // d = 0.45r
    CHECK_NEAR(ldst.at(39, 15).red, dst.at(39, 15).red, 1e-6);

    // Blend 0 == source exactly; blend 0.5 mixes alpha toward opaque.
    mrd::RadialGradientArgs b0 = args;
    b0.blend = 0.f;
    ImageF ident(W, H);
    mrd::GradientRadialRender(src.cview(), ident.view(), b0);
    for (int y = 0; y < H; y += 4)
        for (int x = 0; x < W; x += 4) CHECK(ident.at(x, y).green == 0.6f);
    mrd::RadialGradientArgs b5 = args;
    b5.blend = 0.5f;
    ImageF half(W, H);
    mrd::GradientRadialRender(src.cview(), half.view(), b5);
    CHECK_NEAR(half.at(2, 2).alpha, 0.75f, 1e-5);   // lerp(0.5, 1, 0.5)
    // Premultiplied blend (same class as the transition white-box fix):
    // src{a=.5, r=.3}, grad r=0 at this far corner: (0.15 + (0-0.15)*.5)/.75 = 0.1.
    CHECK_NEAR(half.at(2, 2).red, 0.1f, 1e-5);

    // Frame-relative: ROI window == crop of the full frame.
    ImageF window(10, 8);
    mrd::RadialGradientArgs wargs = args;
    wargs.layer_x0 = 13.f;
    wargs.layer_y0 = 9.f;
    wargs.origin_x = 13;
    wargs.origin_y = 9;
    mrd::GradientRadialRender(src.cview(), window.view(), wargs);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 10; ++x)
            CHECK_NEAR(window.at(x, y).red, dst.at(x + 13, y + 9).red, 1e-6);
}

// ---------------------------------------------------------------- mosaic

void TestMosaic() {
    const int W = 40, H = 25;
    ImageF src(W, H);
    std::mt19937 rng(31);
    std::uniform_real_distribution<float> d(0.f, 1.f);
    for (auto& p : src.px) p = {d(rng), d(rng), d(rng), d(rng)};

    mrd::MosaicArgs args;
    args.cell = 5.f;

    ImageF dst(W, H);
    mrd::MosaicRender(src.cview(), dst.view(), args);

    // Every pixel inside a cell is identical (whole pixel, alpha too), and it
    // equals the cell's center source pixel.
    for (int cy = 0; cy < H / 5; ++cy) {
        for (int cx = 0; cx < W / 5; ++cx) {
            const PxF& center = src.at(cx * 5 + 2, cy * 5 + 2);
            for (int oy = 0; oy < 5; ++oy)
                for (int ox = 0; ox < 5; ++ox) {
                    const PxF& p = dst.at(cx * 5 + ox, cy * 5 + oy);
                    if (p.red != center.red || p.alpha != center.alpha) {
                        CHECK(p.red == center.red && p.alpha == center.alpha);
                        oy = 5;
                        break;
                    }
                }
            ++g_checks;
        }
    }

    // Cell 1 => identity.
    mrd::MosaicArgs one = args;
    one.cell = 1.f;
    ImageF ident(W, H);
    mrd::MosaicRender(src.cview(), ident.view(), one);
    for (int y = 0; y < H; y += 3)
        for (int x = 0; x < W; x += 3) CHECK(ident.at(x, y).green == src.at(x, y).green);

    // Frame-anchored grid: ROI window == crop of the full frame.
    ImageF window(11, 9);
    mrd::MosaicArgs wargs = args;
    wargs.layer_x0 = 7.f;
    wargs.layer_y0 = 6.f;
    wargs.origin_x = 7;
    wargs.origin_y = 6;
    mrd::MosaicRender(src.cview(), window.view(), wargs);
    for (int y = 0; y < 9; ++y)
        for (int x = 0; x < 11; ++x)
            CHECK(window.at(x, y).blue == dst.at(x + 7, y + 6).blue);
}

// ---------------------------------------------------------------- edge trace

void TestEdgeTrace() {
    const int W = 24, H = 12;
    // Vertical step edge 0.2 -> 0.8 at x == 12.
    ImageF src(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = x < 12 ? 0.2f : 0.8f;
            src.at(x, y) = {0.7f, v, v, v};
        }

    mrd::EdgeTraceArgs args;  // WhiteOnBlack, strength 1

    ImageF dst(W, H);
    mrd::EdgeTraceRender(src.cview(), dst.view(), args);

    // Flat regions: zero response; edge columns (11, 12): strong response,
    // symmetric about the step; alpha preserved everywhere.
    CHECK_NEAR(dst.at(4, 6).red, 0.f, 1e-6);
    CHECK_NEAR(dst.at(20, 6).red, 0.f, 1e-6);
    CHECK(dst.at(11, 6).red > 0.4f);
    CHECK_NEAR(dst.at(11, 6).red, dst.at(12, 6).red, 1e-6);
    CHECK(dst.at(11, 6).alpha == 0.7f);

    // Black on White inverts (clamped); Over Source only brightens.
    mrd::EdgeTraceArgs inv = args;
    inv.mode = mrd::EdgeTraceMode::BlackOnWhite;
    ImageF idst(W, H);
    mrd::EdgeTraceRender(src.cview(), idst.view(), inv);
    CHECK_NEAR(idst.at(4, 6).red, 1.f, 1e-6);
    CHECK(idst.at(11, 6).red < 0.6f);

    mrd::EdgeTraceArgs over = args;
    over.mode = mrd::EdgeTraceMode::OverSource;
    ImageF odst(W, H);
    mrd::EdgeTraceRender(src.cview(), odst.view(), over);
    for (int x = 0; x < W; x += 2) CHECK(odst.at(x, 6).red >= src.at(x, 6).red - 1e-6f);
    CHECK_NEAR(odst.at(4, 6).red, 0.2f, 1e-6);  // flat: unchanged

    // Strength 0 kills the response.
    mrd::EdgeTraceArgs zero = args;
    zero.strength = 0.f;
    ImageF zdst(W, H);
    mrd::EdgeTraceRender(src.cview(), zdst.view(), zero);
    CHECK(zdst.at(11, 6).red == 0.f);

    // Sub-window == crop of full frame.
    ImageF window(8, 6);
    mrd::EdgeTraceArgs wargs = args;
    wargs.origin_x = 8;
    wargs.origin_y = 3;
    mrd::EdgeTraceRender(src.cview(), window.view(), wargs);
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 8; ++x)
            CHECK_NEAR(window.at(x, y).green, dst.at(x + 8, y + 3).green, 1e-6);
}

// ---------------------------------------------------------------- transitions

void TestTransitions() {
    const int W = 30, H = 20;
    ImageF a(W, H), b(W, H);
    for (auto& p : a.px) p = {1.f, 0.9f, 0.1f, 0.3f};
    for (auto& p : b.px) p = {0.6f, 0.2f, 0.8f, 0.7f};

    // Dissolve endpoints and midpoint (straight per-channel lerp, alpha too).
    mrd::DissolveArgs d;
    ImageF out(W, H);
    d.mix = 0.f;
    mrd::DissolveRender(a.cview(), b.cview(), out.view(), d);
    CHECK(out.at(5, 5).red == 0.9f && out.at(5, 5).alpha == 1.f);
    d.mix = 1.f;
    mrd::DissolveRender(a.cview(), b.cview(), out.view(), d);
    CHECK(out.at(5, 5).red == 0.2f && out.at(5, 5).alpha == 0.6f);
    // Midpoint: PREMULTIPLIED crossfade (mix RGB*A, mix A, un-premultiply).
    // A{a=1, r=.9,g=.1} B{a=.6, r=.2,g=.8}: pr=.51 pg=.29, oa=.8.
    d.mix = 0.5f;
    mrd::DissolveRender(a.cview(), b.cview(), out.view(), d);
    CHECK_NEAR(out.at(5, 5).red, 0.6375f, 1e-6);
    CHECK_NEAR(out.at(5, 5).green, 0.3625f, 1e-6);
    CHECK_NEAR(out.at(5, 5).alpha, 0.8f, 1e-6);

    // Missing B dissolves toward transparent: coverage fades, straight color
    // holds (premult-correct fade — no darkening toward black).
    mrd::ConstView<PxF> none{};
    d.mix = 0.5f;
    mrd::DissolveRender(a.cview(), none, out.view(), d);
    CHECK_NEAR(out.at(5, 5).alpha, 0.5f, 1e-6);
    CHECK_NEAR(out.at(5, 5).red, 0.9f, 1e-6);

    // Regression (2026-07-16 in-host report): dissolving opaque content toward
    // a low-alpha bright halo (glow over transparency) must NOT wash the mix
    // toward the halo's straight color — the old straight-RGBA lerp produced a
    // "white box" over the glow's whole rect (0.75 here); premult gives ~0.52.
    ImageF gray(W, H), halo(W, H);
    for (auto& p : gray.px) p = {1.f, 0.5f, 0.5f, 0.5f};
    for (auto& p : halo.px) p = {0.05f, 1.f, 1.f, 1.f};
    d.mix = 0.5f;
    mrd::DissolveRender(gray.cview(), halo.cview(), out.view(), d);
    CHECK_NEAR(out.at(5, 5).red, 0.275f / 0.525f, 1e-5);
    CHECK(out.at(5, 5).red < 0.55f);
    CHECK_NEAR(out.at(5, 5).alpha, 0.525f, 1e-6);

    // TransitionMatte endpoints: p=0 -> all A everywhere; p=1 -> all B, even
    // with softness; monotone in progress.
    for (float f : {0.f, 0.3f, 0.7f, 1.f}) {
        CHECK(mrd::TransitionMatte(f, 0.f, 0.3f, false) == 0.f);
        CHECK_NEAR(mrd::TransitionMatte(f, 1.f, 0.3f, false), 1.f, 1e-6);
    }
    float prev = 0.f;
    for (int i = 0; i <= 10; ++i) {
        const float m = mrd::TransitionMatte(0.5f, (float)i / 10.f, 0.25f, false);
        CHECK(m >= prev - 1e-6f);
        prev = m;
    }
    // Invert reverses the reveal ORDER (field -> 1-field), not the direction:
    // endpoints stay pure A / pure B for every field, soft or hard — including
    // fields sitting exactly at 0 or 1 (clamped corners), which a hard edge
    // at progress 0 would otherwise flip (rig finding, session 17).
    CHECK_NEAR(mrd::TransitionMatte(0.4f, 0.6f, 0.2f, true),
               mrd::TransitionMatte(0.6f, 0.6f, 0.2f, false), 1e-6);
    for (float f : {0.f, 0.3f, 1.f}) {
        for (float soft : {0.f, 0.3f}) {
            for (bool inv : {false, true}) {
                CHECK(mrd::TransitionMatte(f, 0.f, soft, inv) == 0.f);
                CHECK(mrd::TransitionMatte(f, 1.f, soft, inv) == 1.f);
            }
        }
    }

    // Circle wipe: at progress 0.5 the region near the center shows B, far
    // corners still show A; at 1.0 everything is B; invert flips.
    mrd::CircleWipeArgs w;
    w.cx = 15.f;
    w.cy = 10.f;
    w.inv_maxdist = 1.f / 18.f;   // ~farthest corner distance
    w.softness = 0.05f;
    w.progress = 0.5f;
    mrd::CircleWipeRender(a.cview(), b.cview(), out.view(), w);
    CHECK(out.at(15, 10).red == 0.2f);        // center: B
    CHECK(out.at(0, 0).red == 0.9f);          // corner: still A
    w.progress = 1.f;
    mrd::CircleWipeRender(a.cview(), b.cview(), out.view(), w);
    CHECK_NEAR(out.at(0, 0).red, 0.2f, 1e-5); // everything B
    w.progress = 0.5f;
    w.invert = true;
    mrd::CircleWipeRender(a.cview(), b.cview(), out.view(), w);
    CHECK(out.at(15, 10).red == 0.9f);        // inverted: center shows A

    // Line wipe: angle 90 (left -> right travel) at mid progress with a hard
    // edge shows B on the left, A on the right; endpoints are pure frames;
    // invert flips sides.
    mrd::LineWipeArgs lw;
    lw.dx = 1.f;                      // 90 degrees: sin=1, cos=0
    lw.dy = 0.f;
    lw.proj_min = 0.f;
    lw.inv_proj_range = 1.f / (float)W;
    lw.softness = 0.f;
    lw.progress = 0.5f;
    mrd::LineWipeRender(a.cview(), b.cview(), out.view(), lw);
    CHECK(out.at(2, 10).red == 0.2f);         // left: B revealed
    CHECK(out.at(W - 3, 10).red == 0.9f);     // right: still A
    lw.progress = 0.f;
    mrd::LineWipeRender(a.cview(), b.cview(), out.view(), lw);
    CHECK(out.at(2, 10).red == 0.9f);         // pure A frame
    lw.progress = 1.f;
    mrd::LineWipeRender(a.cview(), b.cview(), out.view(), lw);
    CHECK(out.at(W - 3, 10).red == 0.2f);     // pure B frame
    lw.progress = 0.5f;
    lw.invert = true;
    mrd::LineWipeRender(a.cview(), b.cview(), out.view(), lw);
    CHECK(out.at(2, 10).red == 0.9f);         // inverted: left shows A

    // Shape-field spot checks for the wipe batch (hard edges, mid progress).
    mrd::RectWipeArgs rw;
    rw.c.progress = 0.5f;
    rw.c.softness = 0.f;
    rw.cx = 15.f;
    rw.cy = 10.f;
    rw.inv_hx = 1.f / 15.f;
    rw.inv_hy = 1.f / 10.f;
    mrd::RectWipeRender(a.cview(), b.cview(), out.view(), rw);
    CHECK(out.at(15, 10).red == 0.2f);        // center: B (field 0)
    CHECK(out.at(1, 1).red == 0.9f);          // corner: A (field ~1)
    CHECK(out.at(15, 6).red == 0.2f);         // 4px up: field 0.4 < 0.5 -> B
    CHECK(out.at(15, 2).red == 0.9f);         // 8px up: field 0.8 -> A

    mrd::ClockWipeArgs cw;
    cw.c.progress = 0.25f;
    cw.c.softness = 0.f;
    cw.cx = 15.f;
    cw.cy = 10.f;
    cw.start_rad = -1.57079632679f;           // start at 12 o'clock
    mrd::ClockWipeRender(a.cview(), b.cview(), out.view(), cw);
    CHECK(out.at(20, 5).red == 0.2f);         // upper-right octant: swept (B)
    CHECK(out.at(10, 5).red == 0.9f);         // upper-left: not yet (A)

    mrd::RingsWipeArgs gw;
    gw.c.progress = 0.4f;
    gw.c.softness = 0.f;
    gw.cx = 15.f;
    gw.cy = 10.f;
    gw.inv_maxdist = 1.f / 18.f;
    gw.rings = 3.f;
    mrd::RingsWipeRender(a.cview(), b.cview(), out.view(), gw);
    CHECK(out.at(15, 10).red == 0.2f);        // band start: B
    CHECK(out.at(15, 10 - 4).red == 0.9f);    // r_norm .222 -> field .667: A
    CHECK(out.at(15, 10 - 7).red == 0.2f);    // r_norm .389 -> field .167: B (next band)

    mrd::StripesWipeArgs sw;
    sw.c.progress = 0.5f;
    sw.c.softness = 0.f;
    sw.dx = 1.f;
    sw.dy = 0.f;
    sw.proj_min = 0.f;
    sw.inv_proj_range = 1.f / (float)W;
    sw.stripes = 3.f;
    mrd::StripesWipeRender(a.cview(), b.cview(), out.view(), sw);
    CHECK(out.at(2, 10).red == 0.2f);         // start of band 1: B
    CHECK(out.at(8, 10).red == 0.9f);         // late band 1: A
    CHECK(out.at(12, 10).red == 0.2f);        // start of band 2: B

    // Bounds guard: dst extends past A on the right by 4px (union-rect case).
    ImageF wide(W + 4, H);
    mrd::DissolveArgs dg;
    dg.mix = 0.f;  // pure A
    mrd::DissolveRender(a.cview(), none, wide.view(), dg);
    CHECK(wide.at(W - 1, 5).red == 0.9f);
    CHECK(wide.at(W + 2, 5).alpha == 0.f);    // beyond A: transparent
}

void TestHoldFrameFootprint() {
    // Hold Frame beyond the layer's own footprint must be TRANSPARENT, not a
    // smear of clamped edge taps (2026-07-21 in-host: Through Blur stretched
    // the incoming layer past its bounds where the union rect exceeded it).
    ImageF src(8, 8);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) src.at(x, y) = {1.f, 0.9f, 0.5f, 0.2f};
    ImageF dst(12, 12);
    mrd::BlurArgs a;
    a.width_x = 2.f;
    a.width_y = 2.f;
    a.filter = BlurFilter::Gauss;
    a.edge = mrd::EdgeMode::HoldFrame;
    a.origin_x = -2;  // src occupies dst columns/rows [2, 10)
    a.origin_y = -2;
    mrd::BlurRender(src.cview(), dst.view(), a);
    CHECK(dst.at(0, 5).alpha == 0.f);   // left of footprint
    CHECK(dst.at(1, 5).alpha == 0.f);   // last outside column
    CHECK(dst.at(11, 5).alpha == 0.f);  // right
    CHECK(dst.at(5, 0).alpha == 0.f);   // above
    CHECK(dst.at(5, 11).alpha == 0.f);  // below
    CHECK(dst.at(2, 5).alpha > 0.99f);  // first footprint column: held, opaque
    CHECK(dst.at(5, 5).alpha > 0.99f);  // interior
    CHECK(dst.at(5, 5).red > 0.89f);    // constant frame preserved inside
}

void TestNoiseExpansion() {
    // INF-03 expansion: ValueNoise01 / Fbm01 / Cellular2 — deterministic,
    // bounded, and actually varying (the organic wipes' field basis).
    float mn = 1e9f, mx = -1e9f;
    for (int i = 0; i < 200; ++i) {
        const float x = (float)(i * 7 % 143) * 3.1f, y = (float)(i * 13 % 97) * 2.3f;
        const float n = mrd::ValueNoise01(x, y, 24.f, 5u);
        CHECK(n >= 0.f && n < 1.f);
        CHECK(n == mrd::ValueNoise01(x, y, 24.f, 5u));  // bit-identical rerun
        const float f = mrd::Fbm01(x, y, 96.f, 11u, 4);
        CHECK(f >= 0.f && f <= 1.f);
        if (f < mn) mn = f;
        if (f > mx) mx = f;
    }
    CHECK(mx - mn > 0.15f);  // usable contrast for a wipe field

    // Lattice interpolation is continuous: a sub-cell step moves the value a little.
    const float n0 = mrd::ValueNoise01(37.3f, 18.9f, 24.f, 5u);
    const float n1 = mrd::ValueNoise01(37.4f, 18.9f, 24.f, 5u);
    CHECK(std::fabs(n1 - n0) < 0.05f);

    // Cellular2: 0 <= F1 <= F2, 3x3-neighborhood bound, salt reshuffles.
    bool salt_differs = false;
    for (int i = 0; i < 100; ++i) {
        const float x = (float)(i * 17 % 211) * 1.7f, y = (float)(i * 29 % 173) * 1.9f;
        float f1, f2, g1, g2;
        mrd::Cellular2(x, y, 32.f, 7u, &f1, &f2);
        CHECK(f1 >= 0.f && f2 >= f1);
        CHECK(f2 < 3.f);  // farthest 3x3 feature point is < sqrt(8)+jitter
        mrd::Cellular2(x, y, 32.f, 7u, &g1, &g2);
        CHECK(g1 == f1 && g2 == f2);
        mrd::Cellular2(x, y, 32.f, 8u, &g1, &g2);
        if (g1 != f1) salt_differs = true;
    }
    CHECK(salt_differs);
}

}  // namespace

// Tier-8 batch 7 semantics (the rig covers parity/endpoints/depth; these pin
// what each transition is FOR).
// ---------------------------------------------------------------- wipe edge (border / glow / gradient / direction)

void TestWipeEdge() {
    using mrd::F4;
    const F4 A{0.9f, 0.1f, 0.3f, 1.f}, B{0.2f, 0.8f, 0.6f, 0.7f};
    auto same = [](const F4& x, const F4& y) { return x.r == y.r && x.g == y.g && x.b == y.b && x.a == y.a; };

    // Defaults leave every wipe exactly as before: WipeShade == PremultMix(TransitionMatte(clamped field)), bit for bit,
    // inverted or not, for fields inside 0..1 and for fields a shape lets overshoot (the old body clamped them first).
    const mrd::WipeEdge none;
    int identical = 0, total = 0;
    for (int fi = -6; fi <= 26; ++fi)
        for (int pi = 0; pi <= 20; ++pi)
            for (float soft : {0.f, 0.05f, 0.3f})
                for (bool inv : {false, true}) {
                    const float raw = fi / 20.f, p = pi / 20.f;
                    const float f = raw < 0.f ? 0.f : (raw > 1.f ? 1.f : raw);
                    const F4 want = mrd::PremultMix(A, B, mrd::TransitionMatte(f, p, soft, inv));
                    identical += same(mrd::WipeShade(raw, 3.f, 4.f, p, soft, inv, A, B, none), want) ? 1 : 0;
                    ++total;
                }
    CHECK(identical == total);

    // The progress envelope: 0 at both ends, 1 once the edge has moved `reach` (here 0.1 at softness 0), smooth.
    CHECK(mrd::WipeEdgeEnvelope(0.f, 0.f, 0.1f) == 0.f && mrd::WipeEdgeEnvelope(1.f, 0.f, 0.1f) == 0.f);
    CHECK(mrd::WipeEdgeEnvelope(0.5f, 0.f, 0.1f) == 1.f && mrd::WipeEdgeEnvelope(0.1f, 0.f, 0.1f) == 1.f);
    CHECK(mrd::WipeEdgeEnvelope(0.02f, 0.f, 0.1f) < mrd::WipeEdgeEnvelope(0.05f, 0.f, 0.1f));
    CHECK_NEAR(mrd::WipeEdgeEnvelope(0.5f, 0.f, 9.f), 1.f, 1e-6);  // a huge reach: up to 1 only at the middle

    // A full edge set: hard band, glow with a fringe and noise.
    mrd::WipeEdge e;
    e.active = 1;
    e.border_half = 0.05f;
    e.border_opacity = 1.f;
    e.border_r = 0.f;
    e.border_g = 0.f;
    e.border_b = 1.f;
    e.glow_r = 1.f;
    e.glow_g = 0.8f;
    e.glow_b = 0.5f;
    e.glow_inv_wr = 1.f / 0.05f;
    e.glow_inv_wg = 1.f / 0.06f;
    e.glow_inv_wb = 1.f / 0.07f;
    e.noise_amp = 0.5f;
    e.noise_cell = 8.f;
    e.noise_phase = 2.3f;
    e.reach = e.border_half + 3.f * 0.07f;

    // Styling never moves the reveal (review 2026-11-06): away from the edge (beyond the band and the glow's reach),
    // a wipe with the band and glow on is the wipe without them, at any progress; the matte is TransitionMatte's.
    int unmoved = 0, far = 0;
    for (float p : {0.2f, 0.5f, 0.8f})
        for (int fi = 0; fi <= 40; ++fi) {
            const float f = fi / 40.f;
            if (std::fabs(f - p) <= e.reach + 0.02f) continue;  // softness 0: the edge's middle is at field = p
            const F4 x = mrd::WipeShade(f, 5.f, 6.f, p, 0.f, false, A, B, e);
            const F4 y = mrd::WipeShade(f, 5.f, 6.f, p, 0.f, false, A, B, none);  // the glow's tail there is ~1e-9
            unmoved += std::max({std::fabs(x.r - y.r), std::fabs(x.g - y.g), std::fabs(x.b - y.b),
                                 std::fabs(x.a - y.a)}) < 1e-5f ? 1 : 0;
            ++far;
        }
    CHECK(far > 40 && unmoved == far);

    // Endpoints stay EXACT A / B with everything on, in both directions (QA item 10), for every field, overshooting too.
    for (int swap = 0; swap < 2; ++swap) {
        e.swap = swap;
        int exact = 0, n = 0;
        for (int fi = -5; fi <= 16; ++fi)
            for (float soft : {0.f, 0.2f})
                for (bool inv : {false, true}) {
                    const float f = fi / 10.f;
                    exact += same(mrd::WipeShade(f, 5.f, 6.f, 0.f, soft, inv, A, B, e), swap ? B : A);
                    exact += same(mrd::WipeShade(f, 5.f, 6.f, 1.f, soft, inv, A, B, e), swap ? A : B);
                    n += 2;
                }
        CHECK(exact == n);
    }
    e.swap = 0;

    // ... and continuous there (review 2026-11-06: the band and glow popped on / off at 0+ / 1- on fields outside 0..1):
    // just after 0% / just before 100%, every field from -0.5 to 1.8 is within 1e-3 of the pure end.
    float worst = 0.f;
    for (int fi = -25; fi <= 90; ++fi)
        for (float soft : {0.f, 0.1f})
            for (float p : {1e-4f, 1.f - 1e-4f}) {
                const float f = fi / 50.f;
                const F4 o = mrd::WipeShade(f, 1.f, 2.f, p, soft, false, A, B, e);
                const F4 end = mrd::PremultMix(A, B, mrd::TransitionMatte(f < 0.f ? 0.f : (f > 1.f ? 1.f : f), p, soft,
                                                                          false));
                worst = std::max({worst, std::fabs(o.r - end.r), std::fabs(o.g - end.g), std::fabs(o.b - end.b),
                                  std::fabs(o.a - end.a)});
            }
    CHECK(worst < 1e-3f);

    // The band sits on the edge: at 50% (softness 0) the edge's middle is at field 0.5; fields within the band's half
    // width of it are the border colour (opaque, opacity 1), fields far from it are untouched A / B.
    mrd::WipeEdge band;
    band.active = 1;
    band.border_half = 0.05f;
    band.border_opacity = 1.f;
    band.border_b = 1.f;
    band.reach = band.border_half;
    const float p = 0.5f;
    const float edge = p;
    const F4 on = mrd::WipeShade(edge + 0.02f, 0.f, 0.f, p, 0.f, false, A, B, band);
    CHECK(on.b == 1.f && on.r == 0.f && on.a == 1.f);
    CHECK(same(mrd::WipeShade(edge + 0.2f, 0.f, 0.f, p, 0.f, false, A, B, band), A));
    const F4 bside = mrd::WipeShade(edge - 0.2f, 0.f, 0.f, p, 0.f, false, A, B, band);  // B (premult round trip)
    CHECK_NEAR(bside.r, B.r, 1e-6);
    CHECK_NEAR(bside.a, B.a, 1e-6);
    // Shift moves it ahead (onto the side still showing A) or behind.
    band.border_shift = 0.1f;
    band.reach = band.border_half + 0.1f;
    CHECK(mrd::WipeShade(edge + 0.1f, 0.f, 0.f, p, 0.f, false, A, B, band).b == 1.f);
    CHECK_NEAR(mrd::WipeShade(edge - 0.02f, 0.f, 0.f, p, 0.f, false, A, B, band).g, B.g, 1e-6);
    // Half opacity mixes the band over what is under it (premultiplied over).
    band.border_shift = 0.f;
    band.reach = band.border_half;
    band.border_opacity = 0.5f;
    const F4 half = mrd::WipeShade(edge + 0.02f, 0.f, 0.f, p, 0.f, false, A, B, band);
    CHECK_NEAR(half.b, 0.5f * 1.f + 0.5f * A.b, 1e-6);
    CHECK_NEAR(half.a, 1.f, 1e-6);
    // Early in the wipe the band is still fading in (the envelope), not popped on.
    band.border_opacity = 1.f;
    const F4 early = mrd::WipeShade(0.01f, 0.f, 0.f, 0.01f, 0.f, false, A, B, band);
    CHECK(early.b > A.b && early.b < 1.f);

    // The band is painted OVER the glow (review 2026-11-06: a bright glow added after the band washed it to white):
    // with a strong white glow on, the band's centre is exactly the border colour, and the glow lights around it.
    mrd::WipeEdge bg = band;
    bg.glow_r = bg.glow_g = bg.glow_b = 3.f;
    bg.glow_inv_wr = bg.glow_inv_wg = bg.glow_inv_wb = 1.f / 0.05f;
    bg.reach = bg.border_half + 3.f * 0.05f;
    const F4 core = mrd::WipeShade(edge + 0.01f, 0.f, 0.f, p, 0.f, false, A, B, bg);
    CHECK(core.r == 0.f && core.g == 0.f && core.b == 1.f && core.a == 1.f);
    const F4 halo = mrd::WipeShade(edge + 0.08f, 0.f, 0.f, p, 0.f, false, A, B, bg);  // just outside the band: lit A
    CHECK(halo.r > A.r && halo.b > A.b);

    // A field that overshoots 0..1 (FBM plateaus) keeps its slope for the band / glow, which fade out where it
    // overshoots by more than their reach: a flat clamped area is not one distance from the edge (it was flooded
    // with the band), and the band still follows the field where it is in range. The matte reads the clamped field.
    mrd::WipeEdge ov = band;
    const float pe = 0.1f;  // the edge's middle at field 0.1, the envelope fully open (reach 0.05)
    int flooded = 0;
    for (float raw : {-0.3f, -0.5f, -0.9f})  // deep in a plateau that clamps to 0
        flooded += mrd::WipeShade(raw, 0.f, 0.f, pe, 0.f, false, A, B, ov).b == 1.f ? 1 : 0;
    CHECK(flooded == 0);
    CHECK(mrd::WipeShade(0.11f, 0.f, 0.f, pe, 0.f, false, A, B, ov).b == 1.f);  // the in-range edge keeps its band
    CHECK(same(mrd::WipeShade(-0.5f, 0.f, 0.f, 0.6f, 0.f, false, A, B, none),
               mrd::WipeShade(0.f, 0.f, 0.f, 0.6f, 0.f, false, A, B, none)));

    // With a Timing Gradient the band stays on the matte's edge (review 2026-11-06): an overshooting pixel whose
    // unclamped, timed field lands on the edge is NOT banded when its matte field (clamped, timed) is elsewhere.
    mrd::WipeEdge gb = band;
    gb.grad_add = 3.f;
    gb.grad_dx = 1.f;
    gb.grad_dy = 0.f;
    gb.grad_inv_range = 1.f / 100.f;
    const float px = 100.f * (0.5f * 4.f + 0.3f) / 3.f;  // (raw -0.3 + 3 ramp) / 4 = 0.5 = the edge at 50%
    CHECK(same(mrd::WipeShade(-0.3f, px, 0.f, 0.5f, 0.f, false, A, B, gb), A));  // its matte field is 0.575: A, no band

    // Invert reverses the pattern's reveal order, not the Timing Gradient's sweep: left still goes first.
    // raw 0.2 inverted is 0.8: the left column's (ramp 0) matte field is 0.8 / 4 = 0.2, the right's (0.8 + 3) / 4 = 0.95,
    // so at 30% the left shows Transition To and the right still this layer.
    mrd::WipeEdge sweep;
    sweep.grad_add = 3.f;
    sweep.grad_dx = 1.f;
    sweep.grad_dy = 0.f;
    sweep.grad_inv_range = 1.f / 100.f;
    CHECK(same(mrd::WipeShade(0.2f, 0.f, 0.f, 0.3f, 0.f, true, A, B, sweep), B));
    CHECK(same(mrd::WipeShade(0.2f, 100.f, 0.f, 0.3f, 0.f, true, A, B, sweep), A));

    // Direction: Wipe On shows the Transition To layer where this layer would still be, and vice versa.
    mrd::WipeEdge sw;
    sw.swap = 1;
    CHECK(same(mrd::WipeShade(0.9f, 0.f, 0.f, 0.5f, 0.f, false, A, B, sw), B));
    CHECK(same(mrd::WipeShade(0.1f, 0.f, 0.f, 0.5f, 0.f, false, A, B, sw), A));

    // Timing gradient: 0 keeps the field; otherwise (f + g * ramp) / (1 + g), so the ends stay 0 / 1 and a pattern
    // reveals ramp-ordered (here left to right over 100 px).
    mrd::WipeEdge gr;
    gr.grad_add = 3.f;
    gr.grad_dx = 1.f;
    gr.grad_dy = 0.f;
    gr.grad_inv_range = 1.f / 100.f;
    CHECK(mrd::WipeTimingField(0.4f, 50.f, 0.f, none) == 0.4f);
    CHECK_NEAR(mrd::WipeTimingField(0.f, 0.f, 0.f, gr), 0.f, 1e-7);
    CHECK_NEAR(mrd::WipeTimingField(1.f, 100.f, 0.f, gr), 1.f, 1e-6);
    CHECK_NEAR(mrd::WipeTimingField(0.5f, 50.f, 0.f, gr), (0.5f + 1.5f) / 4.f, 1e-6);
    CHECK(mrd::WipeTimingField(0.5f, 10.f, 0.f, gr) < mrd::WipeTimingField(0.5f, 90.f, 0.f, gr));
    CHECK(mrd::WipeTimingField(0.f, 150.f, 0.f, gr) <= 1.f);  // past the frame: the ramp clamps

    // Glow adds light: over transparency it creates coverage in the glow colour, nothing far from the edge.
    mrd::WipeEdge gl;
    gl.active = 1;
    gl.glow_r = 2.f;
    gl.glow_g = 1.f;
    gl.glow_b = 0.f;
    gl.glow_inv_wr = gl.glow_inv_wg = gl.glow_inv_wb = 1.f / 0.05f;
    gl.reach = 0.15f;
    const F4 clear{0.f, 0.f, 0.f, 0.f};
    const float e0 = 0.5f;  // softness 0: the edge's middle at 50%
    const F4 lit = mrd::WipeShade(e0, 0.f, 0.f, 0.5f, 0.f, false, clear, clear, gl);
    CHECK(lit.a == 1.f && lit.r == 2.f && lit.g == 1.f && lit.b == 0.f);
    const F4 near = mrd::WipeShade(e0 + 0.05f, 0.f, 0.f, 0.5f, 0.f, false, clear, clear, gl);  // one width out
    CHECK_NEAR(near.a, 2.f * std::exp(-1.f), 1e-5);  // the brightest channel's lobe
    CHECK_NEAR(near.r / near.g, 2.f, 1e-4);  // the colour holds as it fades
    CHECK(mrd::WipeShade(e0 + 0.4f, 0.f, 0.f, 0.5f, 0.f, false, clear, clear, gl).a < 1e-12f);
    // Over an opaque picture the glow brightens without changing coverage.
    const F4 over = mrd::WipeShade(e0, 0.f, 0.f, 0.5f, 0.f, false, A, A, gl);
    CHECK(over.a == 1.f && over.r > A.r && over.b == A.b);

    // The boil is continuous: across a whole-number phase (a reseed) the noise does not jump.
    mrd::WipeEdge bo = gl;
    bo.noise_amp = 1.f;
    bo.noise_cell = 7.f;
    float jump = 0.f;
    for (int k = 0; k < 40; ++k) {
        const float x = 3.f + 5.3f * k, y = 2.f + 3.1f * k;
        bo.noise_phase = 5.f - 1e-4f;
        const F4 a1 = mrd::WipeShade(e0, x, y, 0.5f, 0.f, false, clear, clear, bo);
        bo.noise_phase = 5.f;
        const F4 a2 = mrd::WipeShade(e0, x, y, 0.5f, 0.f, false, clear, clear, bo);
        jump = std::max(jump, std::fabs(a1.r - a2.r));
    }
    CHECK(jump < 1e-3f);
    // ... and it does modulate (not a constant): two places differ.
    bo.noise_phase = 1.5f;
    CHECK(mrd::WipeShade(e0, 3.f, 3.f, 0.5f, 0.f, false, clear, clear, bo).r !=
          mrd::WipeShade(e0, 40.f, 25.f, 0.5f, 0.f, false, clear, clear, bo).r);

    // Through a renderer: a pattern wipe with defaults renders as before (the shared body), and the edge shows up.
    const int W = 24, H = 16;
    ImageF ia(W, H), ib(W, H), o1(W, H), o2(W, H);
    for (auto& px : ia.px) px = {1.f, 0.9f, 0.1f, 0.3f};
    for (auto& px : ib.px) px = {1.f, 0.2f, 0.8f, 0.6f};
    mrd::RectWipeArgs rw;
    rw.c.progress = 0.5f;
    rw.c.softness = 0.f;
    rw.cx = 12.f;
    rw.cy = 8.f;
    rw.inv_hx = 1.f / 12.f;
    rw.inv_hy = 1.f / 8.f;
    mrd::RectWipeRender(ia.cview(), ib.cview(), o1.view(), rw);
    rw.c.e = band;
    rw.c.e.border_opacity = 1.f;
    mrd::RectWipeRender(ia.cview(), ib.cview(), o2.view(), rw);
    int blue = 0;
    for (int i = 0; i < W * H; ++i) blue += o2.px[(size_t)i].blue == 1.f ? 1 : 0;
    CHECK(blue > 0 && o1.at(12, 8).red == 0.2f);
}

void TestTransitionsX() {
    const int W = 24, H = 16;
    ImageF a(W, H), b(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = x < W / 2 ? 0.1f : 0.9f;  // dark left, bright right
            a.at(x, y) = PxF{1.f, v, v, v};
            b.at(x, y) = PxF{1.f, 0.5f, 0.2f, 0.7f};
        }
    // Luma (From layer), hard edge at 50%: dark pixels changed, bright not.
    mrd::LumaDissolveArgs la;
    la.source = 1;
    la.c.progress = 0.5f;
    la.c.softness = 0.f;
    mrd::LumaDissolveRender(a.cview(), b.cview(), out.view(), la);
    CHECK(out.at(2, 5).red == 0.5f);   // dark -> B
    CHECK(out.at(W - 3, 5).red == 0.9f);  // bright -> still A
    la.c.invert = true;                // Bright First
    mrd::LumaDissolveRender(a.cview(), b.cview(), out.view(), la);
    CHECK(out.at(2, 5).red == 0.1f);
    CHECK(out.at(W - 3, 5).red == 0.5f);
    CHECK_NEAR(mrd::LumaPremult01(F4{1.f, 1.f, 1.f, 0.5f}), 0.5f, 1e-6);

    // Static: fraction of pixels switched tracks progress (uniform hash field).
    mrd::StaticDissolveArgs sa;
    sa.c.progress = 0.3f;
    sa.c.softness = 0.f;
    sa.static_amount = 0.f;
    ImageF big_a(64, 64), big_b(64, 64), big_o(64, 64);
    for (auto& px : big_a.px) px = PxF{1.f, 0.f, 0.f, 0.f};
    for (auto& px : big_b.px) px = PxF{1.f, 1.f, 1.f, 1.f};
    mrd::StaticDissolveRender(big_a.cview(), big_b.cview(), big_o.view(), sa);
    int switched = 0;
    for (auto& px : big_o.px) switched += px.red > 0.5f;
    CHECK(std::abs(switched - (int)(0.3f * 4096)) < 160);
    // Static overlay never touches alpha and vanishes at the endpoints.
    sa.static_amount = 1.f;
    sa.c.progress = 0.5f;
    mrd::StaticDissolveRender(big_a.cview(), big_b.cview(), big_o.view(), sa);
    CHECK(big_o.at(3, 3).alpha == 1.f);

    // Diffuse: amount 0 is a plain premultiplied dissolve.
    mrd::DiffuseDissolveArgs da;
    da.progress = 0.4f;
    da.amount_x = da.amount_y = 0.f;
    mrd::DiffuseDissolveRender(a.cview(), b.cview(), out.view(), da);
    CHECK_NEAR(out.at(2, 2).red, 0.1f + (0.5f - 0.1f) * 0.4f, 1e-6);
    // Offsets are bounded by the amount (sample stays within +-amount).
    float ox, oy;
    for (int i = 0; i < 200; ++i) {
        mrd::DiffuseOffset((float)i * 3.7f, (float)i * 1.3f, 77u, &ox, &oy);
        CHECK(ox >= -1.f && ox <= 1.f && oy >= -1.f && oy <= 1.f);
    }

    // Tile scatter: spread 0 + shrink 0 = tiles never move -> plain smoothstep
    // crossfade; and every pixel stays covered by its own tile.
    mrd::TileScatterArgs ta;
    ta.progress = 0.5f;
    ta.spread = 0.f;
    ta.shrink = 0.f;
    ta.tile = 8.f;
    mrd::TileScatterRender(a.cview(), b.cview(), out.view(), ta);
    CHECK_NEAR(out.at(2, 2).red, 0.1f + (0.5f - 0.1f) * 0.5f, 1e-6);
    CHECK(out.at(W - 1, H - 1).alpha == 1.f);
    CHECK(mrd::TileScatterReach(1.5f, 1.f) == 3);
    CHECK(mrd::TileScatterReach(0.f, 0.7f) == 1);
}

// Warp engine (INF-02 remap): sampler contract + edge policies.
void TestWarpEngine() {
    const int W = 8, H = 6;
    ImageF src(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            src.at(x, y) = PxF{0.5f + 0.05f * x, 0.1f * x, 0.1f * y, 0.3f};
    // Identity map is bit-exact (exact pixel centers bypass interpolation).
    mrd::WarpCommon c;
    mrd::WarpBody(src.cview(), out.view(), c, [](float lx, float ly, float* sx, float* sy) {
        *sx = lx;
        *sy = ly;
    });
    bool exact = true;
    for (int i = 0; i < W * H; ++i) {
        exact = exact && out.px[i].red == src.px[i].red && out.px[i].alpha == src.px[i].alpha;
    }
    CHECK(exact);
    // Half-pixel shift = premultiplied average of the two neighbors.
    const F4 h = mrd::WarpSample(src.cview(), 2.0f, 1.5f, mrd::WarpEdge::Transparent);
    // PxF is {alpha, red, green, blue}: taps x=1,2 have a = 0.55/0.6, r = 0.1/0.2.
    CHECK_NEAR(h.r, (0.1f * 0.55f + 0.2f * 0.6f) / (0.55f + 0.6f), 1e-6);
    CHECK_NEAR(h.a, (0.55f + 0.6f) / 2.f, 1e-6);
    // A transparent neighbor never bleeds color (premultiplied weights).
    ImageF two(2, 1);
    two.at(0, 0) = PxF{1.f, 0.2f, 0.4f, 0.6f};
    two.at(1, 0) = PxF{0.f, 1.f, 1.f, 1.f};  // transparent white
    const F4 m = mrd::WarpSample(two.cview(), 1.0f, 0.5f, mrd::WarpEdge::Transparent);
    CHECK_NEAR(m.r, 0.2f, 1e-6);
    CHECK_NEAR(m.a, 0.5f, 1e-6);
    // Edge policies on tap indices.
    CHECK(mrd::WarpTap(-1, 8, mrd::WarpEdge::Transparent) == -1);
    CHECK(mrd::WarpTap(-1, 8, mrd::WarpEdge::Repeat) == 7);
    CHECK(mrd::WarpTap(9, 8, mrd::WarpEdge::Repeat) == 1);
    CHECK(mrd::WarpTap(-1, 8, mrd::WarpEdge::Mirror) == 0);
    CHECK(mrd::WarpTap(8, 8, mrd::WarpEdge::Mirror) == 7);
    CHECK(mrd::WarpTap(17, 8, mrd::WarpEdge::Mirror) == 1);
    CHECK(mrd::WarpTap(-5, 8, mrd::WarpEdge::Hold) == 0);
    CHECK(mrd::WarpTap(20, 8, mrd::WarpEdge::Hold) == 7);
    // Far outside + Transparent = nothing; Hold = the edge pixel.
    CHECK(mrd::WarpSample(src.cview(), -10.f, 2.5f, mrd::WarpEdge::Transparent).a == 0.f);
    const F4 held = mrd::WarpSample(src.cview(), -10.f, 2.5f, mrd::WarpEdge::Hold);
    CHECK_NEAR(held.r, 0.f, 1e-6);   // column 0
    CHECK_NEAR(held.g, 0.2f, 1e-6);  // row 2
    // 2x2 antialias of a constant image stays constant.
    ImageF flat(4, 4), fo(4, 4);
    for (auto& px : flat.px) px = PxF{0.8f, 0.25f, 0.5f, 0.75f};
    mrd::WarpCommon aa;
    aa.ss = 2;
    aa.edge = mrd::WarpEdge::Hold;
    mrd::WarpBody(flat.cview(), fo.view(), aa, [](float lx, float ly, float* sx, float* sy) {
        *sx = lx * 0.7f + 0.3f;
        *sy = ly * 0.7f;
    });
    CHECK_NEAR(fo.at(2, 2).red, 0.25f, 1e-6);
    CHECK_NEAR(fo.at(2, 2).alpha, 0.8f, 1e-6);
    // Map spot checks: vortex/fisheye/magnify are identity at their centers'
    // antipodes of influence; transform with the identity matrix is identity.
    mrd::TransformWarpArgs t;
    float sx, sy;
    mrd::MapTransform(t, 12.5f, 7.5f, &sx, &sy);
    CHECK(sx == 12.5f && sy == 7.5f);
    mrd::VortexWarpArgs v;
    v.cx = 10.f;
    v.cy = 10.f;
    v.inv_radius = 0.1f;
    v.twist = 3.f;
    mrd::MapVortex(v, 30.f, 10.f, &sx, &sy);  // outside the radius, no offset
    CHECK_NEAR(sx, 30.f, 1e-5);
    CHECK_NEAR(sy, 10.f, 1e-5);
    mrd::FisheyeWarpArgs f;
    f.inv_radius = 0.01f;
    f.expo = 2.f;
    mrd::MapFisheye(f, 50.f, 0.f, &sx, &sy);  // rn 0.5, e 2 -> 0.25 of R
    CHECK_NEAR(sx, 25.f, 1e-4);
    mrd::MagnifyWarpArgs mg;
    mg.inv_rx = mg.inv_ry = 0.01f;
    mg.inv_mag = 0.5f;
    mg.soft = 0.f;
    mrd::MapMagnify(mg, 20.f, 0.f, &sx, &sy);  // inside: halved toward center
    CHECK_NEAR(sx, 10.f, 1e-5);
    mrd::MapMagnify(mg, 200.f, 0.f, &sx, &sy);  // outside: identity
    CHECK_NEAR(sx, 200.f, 1e-5);
    // Polar round trip: rect->polar of the polar->rect image point returns it.
    mrd::PolarWarpArgs pa;
    pa.cx = 50.f;
    pa.cy = 50.f;
    pa.r_in = 10.f;
    pa.r_out = 40.f;
    pa.fw = 100.f;
    pa.fh = 60.f;
    pa.mode = 2;
    float qx, qy;
    mrd::MapPolar(pa, 30.f, 20.f, &qx, &qy);  // rect point -> disk point
    pa.mode = 1;
    mrd::MapPolar(pa, qx, qy, &sx, &sy);      // disk point -> rect point
    CHECK_NEAR(sx, 30.f, 1e-3);
    CHECK_NEAR(sy, 20.f, 1e-3);
}

// Tier-3 batch B map semantics.
void TestWarpsB() {
    // Square->quad maps the unit corners onto the quad; the inverse maps back.
    const double q[8] = {10, 20, 110, 25, 100, 90, 5, 80};
    double m[9], mi[9];
    CHECK(mrd::SquareToQuad(q, m));
    CHECK(mrd::Invert3x3(m, mi));
    const double us[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (int k = 0; k < 4; ++k) {
        const double u = us[k][0], v = us[k][1];
        const double w = m[6] * u + m[7] * v + m[8];
        CHECK_NEAR((m[0] * u + m[1] * v + m[2]) / w, q[2 * k], 1e-9);
        CHECK_NEAR((m[3] * u + m[4] * v + m[5]) / w, q[2 * k + 1], 1e-9);
    }
    mrd::HomographyWarpArgs h;
    for (int i = 0; i < 9; ++i) h.h[i] = (float)mi[i];
    float sx, sy;
    mrd::MapHomography(h, 100.f, 90.f, &sx, &sy);  // LR corner -> unit (1,1)
    CHECK_NEAR(sx, 1.f, 1e-4);
    CHECK_NEAR(sy, 1.f, 1e-4);
    h.h[6] = 0.f; h.h[7] = 0.f; h.h[8] = -1.f;      // behind the camera
    mrd::MapHomography(h, 1.f, 1.f, &sx, &sy);
    CHECK(sx >= 1.0e29f);  // kWarpOutside sentinel
    CHECK(mrd::WarpSample(ImageF(2, 2).cview(), mrd::kWarpOutside, 0.f, mrd::WarpEdge::Repeat).a == 0.f);

    // Edge stretch: frame ends and center are fixed points; monotonic.
    mrd::EdgeStretchArgs es;
    es.extent = 200.f;
    es.half_out = 0.3f;
    es.half_src = 0.4f;
    mrd::MapEdgeStretch(es, 0.f, 5.f, &sx, &sy);
    CHECK_NEAR(sx, 0.f, 1e-4);
    mrd::MapEdgeStretch(es, 200.f, 5.f, &sx, &sy);
    CHECK_NEAR(sx, 200.f, 1e-3);
    mrd::MapEdgeStretch(es, 100.f, 5.f, &sx, &sy);
    CHECK_NEAR(sx, 100.f, 1e-4);
    CHECK(sy == 5.f);
    float prev = -1.f;
    bool mono = true;
    for (int i = 0; i <= 200; ++i) {
        mrd::MapEdgeStretch(es, (float)i, 0.f, &sx, &sy);
        mono = mono && sx >= prev;
        prev = sx;
    }
    CHECK(mono);

    // Tile scramble with Amount 0 and no flip is the identity.
    mrd::TileScrambleArgs ts;
    ts.amount = 0.f;
    mrd::MapTileScramble(ts, 37.5f, 12.25f, &sx, &sy);
    CHECK(sx == 37.5f && sy == 12.25f);
    // Flip mirrors within the tile: stays inside [x0, x0 + tw).
    ts.flip = 1;
    for (int i = 0; i < 64; ++i) {
        const float x = 64.f * 3.f + 0.5f + (float)i;
        mrd::MapTileScramble(ts, x, 10.5f, &sx, &sy);
        CHECK(sx >= 192.f && sx <= 256.f);
    }

    // Bubble with zero amplitude is the identity.
    mrd::BubbleWarpArgs bw;
    bw.amp[0] = 0.f;
    mrd::MapBubble(bw, 12.5f, 40.5f, &sx, &sy);
    CHECK(sx == 12.5f && sy == 40.5f);

    // Chroma band weights: per-channel normalized sums are exactly neutral.
    for (int n = 3; n <= 12; ++n) {
        float nr, ng, nb, sr = 0.f, sg = 0.f, sb = 0.f;
        mrd::ChromaWarpNorms(n, &nr, &ng, &nb);
        for (int i = 0; i < n; ++i) {
            float wr, wg, wb;
            mrd::ChromaBandWeights(((float)i + 0.5f) / (float)n, &wr, &wg, &wb);
            sr += wr * nr;
            sg += wg * ng;
            sb += wb * nb;
        }
        CHECK_NEAR(sr, 1.f, 1e-5);
        CHECK_NEAR(sg, 1.f, 1e-5);
        CHECK_NEAR(sb, 1.f, 1e-5);
    }
    // Chroma warp with From == To (identity transforms) reproduces the source.
    ImageF src(6, 4), out(6, 4);
    for (int i = 0; i < 24; ++i) src.px[i] = PxF{1.f, 0.1f * (i % 6), 0.2f, 0.05f * (i / 6)};
    mrd::ChromaWarpArgs ca;
    ca.s0 = ca.s1 = 1.f;
    ca.bands = 7;
    mrd::ChromaWarpNorms(7, &ca.norm_r, &ca.norm_g, &ca.norm_b);
    mrd::ChromaWarpRender(src.cview(), out.view(), ca);
    CHECK_NEAR(out.at(3, 2).red, src.at(3, 2).red, 1e-5);
    CHECK_NEAR(out.at(3, 2).blue, src.at(3, 2).blue, 1e-5);
}

// Kaleidoscope folds + fly's-eye cells (T3-29..37).
void TestKaleido() {
    // Fold: identity on [-0.5, 0.5], mirrors at +-0.5, period 2.
    for (float x : {-0.5f, -0.2f, 0.f, 0.3f, 0.5f}) CHECK_NEAR(mrd::KaleidoFold(x), x, 1e-6);
    CHECK_NEAR(mrd::KaleidoFold(0.7f), 0.3f, 1e-6);
    CHECK_NEAR(mrd::KaleidoFold(-0.8f), -0.2f, 1e-6);
    CHECK_NEAR(mrd::KaleidoFold(2.3f), 0.3f, 1e-5);
    mrd::KaleidoArgs a;
    a.size = 10.f;
    float sx, sy, tx, ty;
    // Squares: identity inside the center tile; mirror-symmetric across its edge.
    a.mode = 1;
    mrd::MapKaleido(a, 3.f, -2.f, &sx, &sy);
    CHECK_NEAR(sx, 3.f, 1e-5);
    CHECK_NEAR(sy, -2.f, 1e-5);
    mrd::MapKaleido(a, 5.f + 1.5f, 1.f, &sx, &sy);
    mrd::MapKaleido(a, 5.f - 1.5f, 1.f, &tx, &ty);
    CHECK_NEAR(sx, tx, 1e-4);
    // Octagons: 8-fold symmetric about the tile center.
    a.mode = 3;
    mrd::MapKaleido(a, 3.f, 1.f, &sx, &sy);
    mrd::MapKaleido(a, -1.f, 3.f, &tx, &ty);
    CHECK_NEAR(sx, tx, 1e-5);
    CHECK_NEAR(sy, ty, 1e-5);
    // Radial: mirror-symmetric about the first wedge boundary.
    a.mode = 5;
    a.slices = 6.f;
    const float w = 3.14159265f / 6.f;
    mrd::MapKaleido(a, 4.f * std::cos(w - 0.1f), 4.f * std::sin(w - 0.1f), &sx, &sy);
    mrd::MapKaleido(a, 4.f * std::cos(w + 0.1f), 4.f * std::sin(w + 0.1f), &tx, &ty);
    CHECK_NEAR(sx, tx, 1e-4);
    CHECK_NEAR(sy, ty, 1e-4);
    // Triangles: 60-degree mirror symmetry about a lattice vertex (the center).
    a.mode = 4;
    mrd::MapKaleido(a, 3.f * std::cos(0.2f), 3.f * std::sin(0.2f), &sx, &sy);
    mrd::MapKaleido(a, 3.f * std::cos(-0.2f), 3.f * std::sin(-0.2f), &tx, &ty);
    CHECK_NEAR(sx, tx, 1e-4);
    CHECK_NEAR(sy, ty, 1e-4);
    // ... and 120-degree rotational (two mirrors).
    mrd::MapKaleido(a, 3.f * std::cos(0.2f + 2.0943951f), 3.f * std::sin(0.2f + 2.0943951f), &tx, &ty);
    mrd::MapKaleido(a, 3.f * std::cos(0.2f), 3.f * std::sin(0.2f), &sx, &sy);
    CHECK_NEAR(sx, tx, 1e-4);
    CHECK_NEAR(sy, ty, 1e-4);

    // Fly's eye: follow 1 + zoom 1 is the identity; follow 0 repeats one view.
    mrd::FlyEyeArgs f;
    f.cw = f.ch = 20.f;
    f.inv_zoom = 1.f;
    f.follow = 1.f;
    mrd::MapFlyEye(f, 33.5f, 17.5f, &sx, &sy);
    CHECK_NEAR(sx, 33.5f, 1e-5);
    CHECK_NEAR(sy, 17.5f, 1e-5);
    f.follow = 0.f;
    f.in_x = 100.f;
    f.in_y = 100.f;
    mrd::MapFlyEye(f, 5.f, 5.f, &sx, &sy);       // cell (0,0) center (10,10)
    mrd::MapFlyEye(f, 25.f, 45.f, &tx, &ty);     // cell (1,2) center (30,50)
    CHECK_NEAR(sx, tx, 1e-5);
    CHECK_NEAR(sy, ty, 1e-5);
    // Circles: outside the radius is transparent (sentinel) or the plain source.
    f.mode = 3;
    f.radius = 0.25f;
    f.follow = 1.f;
    mrd::MapFlyEye(f, 10.f, 8.66f, &sx, &sy);    // between lens centers
    CHECK(sx >= 1.0e29f);
    f.background = 2;
    mrd::MapFlyEye(f, 10.f, 8.66f, &sx, &sy);
    CHECK_NEAR(sx, 10.f, 1e-5);
}

// Color-op engine invariants (every op's defining identity).
void TestColorOps() {
    const F4 c{0.7f, 0.35f, 0.15f, 0.8f};
    const float y = mrd::OpLuma(c.r, c.g, c.b);
    mrd::ColorOpArgs a;
    F4 o;
    // Gamma exponent 1 = identity; negative HDR mirrored, not clipped.
    a.op = mrd::kOpGamma;
    a.p[0] = a.p[1] = a.p[2] = 1.f;
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK(o.r == c.r && o.g == c.g && o.b == c.b && o.a == c.a);
    a.p[0] = 0.5f;
    o = mrd::ColorOp(a, F4{-0.25f, 0.f, 0.f, 1.f}, 0.f, 0.f);
    CHECK_NEAR(o.r, -0.5f, 1e-6);
    // Invert brightness keeps chroma; invert color keeps brightness; twice = identity.
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpInvert;
    a.p[0] = 1.f;
    a.i[0] = 6;
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK_NEAR(mrd::OpLuma(o.r, o.g, o.b), 1.f - y, 1e-5);
    CHECK_NEAR(o.r - o.g, c.r - c.g, 1e-6);
    a.i[0] = 7;
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK_NEAR(mrd::OpLuma(o.r, o.g, o.b), y, 1e-5);
    a.i[0] = 8;
    o = mrd::ColorOp(a, mrd::ColorOp(a, c, 0.f, 0.f), 0.f, 0.f);
    CHECK_NEAR(o.r, c.r, 1e-6);
    CHECK_NEAR(o.a, c.a, 1e-6);
    // Chroma clamp at full scale and a generous limit is the identity.
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpChromaClamp;
    a.p[0] = 1.f;
    a.p[1] = 10.f;
    a.p[2] = 1.f;
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK_NEAR(o.r, c.r, 1e-5);
    CHECK_NEAR(o.g, c.g, 1e-5);
    CHECK_NEAR(o.b, c.b, 1e-5);
    a.p[0] = 0.f;  // zero chroma -> gray at the same luma
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK_NEAR(o.r, y, 1e-5);
    CHECK_NEAR(o.b, y, 1e-5);
    // Matrix identity; shuffle identity.
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpMatrix;
    a.p[0] = a.p[5] = a.p[10] = 1.f;
    a.p[12] = 1.f;
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK(o.r == c.r && o.g == c.g && o.b == c.b);
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpChannelShuffle;
    a.i[0] = 1; a.i[1] = 2; a.i[2] = 3; a.i[3] = 4;
    a.p[0] = a.p[1] = a.p[2] = a.p[3] = 1.f;
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK(o.r == c.r && o.g == c.g && o.b == c.b && o.a == c.a);
    // Posterize: outputs are on the level grid.
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpPosterize;
    a.p[0] = 5.f;
    a.i[0] = 1;
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK_NEAR(o.r * 4.f, std::floor(o.r * 4.f + 0.5f), 1e-5);
    CHECK_NEAR(o.r, 0.75f, 1e-6);
    // Solarize hard at 0.5: 0.7 -> 0.3, 0.15 untouched.
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpSolarize;
    a.p[0] = 0.5f;
    a.i[0] = 1;
    o = mrd::ColorOp(a, c, 0.f, 0.f);
    CHECK_NEAR(o.r, 0.3f, 1e-6);
    CHECK_NEAR(o.b, 0.15f, 1e-6);
    // Tones: black maps to the first color, white to the last.
    for (int op : {mrd::kOpDuotone, mrd::kOpTritone, mrd::kOpQuadtone}) {
        a = mrd::ColorOpArgs{};
        a.op = op;
        for (int k = 0; k < 12; ++k) a.p[k] = 0.05f * (float)(k + 1);
        a.p[7] = op == mrd::kOpDuotone ? 1.f : a.p[7];
        a.p[9] = op == mrd::kOpTritone ? 0.5f : a.p[9];
        const int amt = op == mrd::kOpDuotone ? 6 : op == mrd::kOpTritone ? 10 : 12;
        a.p[amt] = 1.f;
        const int last = op == mrd::kOpDuotone ? 3 : op == mrd::kOpTritone ? 6 : 9;
        o = mrd::ColorOp(a, F4{0.f, 0.f, 0.f, 1.f}, 0.f, 0.f);
        CHECK_NEAR(o.r, a.p[0], 1e-6);
        o = mrd::ColorOp(a, F4{1.f, 1.f, 1.f, 1.f}, 0.f, 0.f);
        CHECK_NEAR(o.b, a.p[last + 2], 1e-6);
    }
    // Monochrome with normalized weights keeps gray gray.
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpMonochrome;
    a.p[0] = 0.2f; a.p[1] = 0.5f; a.p[2] = 0.3f;
    a.p[3] = a.p[4] = a.p[5] = 1.f;
    a.p[6] = 1.f;
    o = mrd::ColorOp(a, F4{0.4f, 0.4f, 0.4f, 1.f}, 0.f, 0.f);
    CHECK_NEAR(o.r, 0.4f, 1e-6);
    CHECK_NEAR(o.g, 0.4f, 1e-6);
    // Linear gradient: start/end colors at the endpoints (Normal, opaque).
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpLinearGradient;
    a.p[0] = 0.f; a.p[1] = 0.f; a.p[2] = 100.f; a.p[3] = 0.f;
    a.p[4] = 0.1f; a.p[7] = 0.9f;
    a.p[11] = 1.f;
    a.i[0] = 1;
    a.i[1] = 1;
    o = mrd::ColorOp(a, F4{0.5f, 0.5f, 0.5f, 0.f}, -5.f, 3.f);
    CHECK_NEAR(o.r, 0.1f, 1e-6);
    CHECK(o.a == 1.f);
    o = mrd::ColorOp(a, F4{0.5f, 0.5f, 0.5f, 0.f}, 50.f, 3.f);
    CHECK_NEAR(o.r, 0.5f, 1e-6);
    // Zebra tone at phase 0: black -> 0, cycles=1 white -> 0 again.
    a = mrd::ColorOpArgs{};
    a.op = mrd::kOpZebraTone;
    a.p[0] = 1.f;
    a.p[2] = 1.f;
    a.i[0] = 1;
    o = mrd::ColorOp(a, F4{0.f, 0.f, 0.f, 1.f}, 0.f, 0.f);
    CHECK_NEAR(o.r, 0.f, 1e-6);
    o = mrd::ColorOp(a, F4{0.5f, 0.5f, 0.5f, 1.f}, 0.f, 0.f);
    CHECK_NEAR(o.r, 1.f, 1e-5);
}

// Texture engine invariants (T4 textures).
void TestTextures() {
    // Evolution: integer z hits a pure 2D slice; continuous across integers.
    const float n0 = mrd::EvoNoise01(37.f, 91.f, 50.f, 7u, 0.f);
    CHECK(n0 == mrd::ValueNoise01(37.f, 91.f, 50.f, 7u));
    const float lo = mrd::EvoNoise01(37.f, 91.f, 50.f, 7u, 0.9999f);
    const float hi = mrd::EvoNoise01(37.f, 91.f, 50.f, 7u, 1.0001f);
    CHECK_NEAR(lo, hi, 1e-3);
    CHECK_NEAR(mrd::EvoFbm01(1.f, 2.f, 80.f, 3u, 1, 0.f), mrd::ValueNoise01(1.f, 2.f, 80.f, 3u), 1e-6);
    // Deterministic + in range for every kind; opacity 0 returns the source.
    mrd::TextureArgs a;
    a.cell = 60.f;
    a.octaves = 3;
    a.k[0] = 1.f; a.k[2] = 1.f; a.k[3] = 3.f; a.k[4] = 0.1f;
    const F4 src{0.3f, 0.4f, 0.5f, 0.6f};
    for (int kind = 1; kind <= 25; ++kind) {
        a.kind = kind;
        const F4 t1 = mrd::TextureEval(a, 33.5f, 21.5f, 0.4f);
        const F4 t2 = mrd::TextureEval(a, 33.5f, 21.5f, 0.4f);
        CHECK(t1.r == t2.r && t1.g == t2.g && t1.b == t2.b);
        CHECK(std::isfinite(t1.r) && std::isfinite(t1.g) && std::isfinite(t1.b));
        a.opacity = 0.f;
        const F4 o = mrd::TexturePixel(a, src, 33.5f, 21.5f);
        CHECK(o.r == src.r && o.a == src.a);
        a.opacity = 1.f;
    }
    // Colorize: ramp endpoints; normal+fill makes the layer opaque.
    a.kind = mrd::kTexClouds;
    a.k[0] = 0.f;   // contrast 0 -> constant 0.5 + brightness
    a.k[1] = -0.5f; // -> 0
    a.color_mode = 3;
    a.c0[0] = 0.2f; a.c1[0] = 0.9f;
    F4 o = mrd::TexturePixel(a, F4{0.f, 0.f, 0.f, 0.f}, 5.f, 5.f);
    CHECK_NEAR(o.r, 0.2f, 1e-6);
    CHECK(o.a == 1.f);
    a.k[1] = 0.5f;  // -> 1
    o = mrd::TexturePixel(a, F4{0.f, 0.f, 0.f, 0.f}, 5.f, 5.f);
    CHECK_NEAR(o.r, 0.9f, 1e-6);
    // Multiply blend with a white texture leaves the source unchanged.
    a.color_mode = 2;
    a.blend = 2;
    o = mrd::TexturePixel(a, src, 5.f, 5.f);
    CHECK_NEAR(o.g, src.g, 1e-6);
    // Frame anchoring: shifting by a whole preview px at half res samples the
    // same full-res point as full res at twice the offset.
    mrd::TextureArgs h = a;
    h.kind = mrd::kTexClouds;
    h.k[0] = 1.f; h.k[1] = 0.f;
    h.inv_dsx = h.inv_dsy = 2.f;
    mrd::TextureArgs f = h;
    f.inv_dsx = f.inv_dsy = 1.f;
    CHECK(mrd::TextureEval(h, 10.f, 7.f, 0.f).r == mrd::TextureEval(f, 20.f, 14.f, 0.f).r);

    // Coverage kinds. Shape: a soft circle (0 points) fills its inside only;
    // an outline covers the rim, not the middle.
    mrd::TextureArgs sh;
    sh.kind = mrd::kTexShape;
    sh.k[0] = 50.f; sh.k[1] = 50.f; sh.k[2] = 20.f; sh.k[3] = 0.f;
    sh.k[4] = 0.5f; sh.k[5] = 1.f; sh.k[8] = 0.5f;
    CHECK_NEAR(mrd::TextureEval(sh, 50.f, 50.f, 0.f).a, 1.f, 1e-6);
    CHECK_NEAR(mrd::TextureEval(sh, 70.f, 50.f, 0.f).a, 0.5f, 1e-6);
    CHECK_NEAR(mrd::TextureEval(sh, 90.f, 50.f, 0.f).a, 0.f, 1e-6);
    sh.k[9] = 4.f;
    CHECK_NEAR(mrd::TextureEval(sh, 50.f, 50.f, 0.f).a, 0.f, 1e-6);
    CHECK_NEAR(mrd::TextureEval(sh, 70.f, 50.f, 0.f).a, 1.f, 1e-6);
    // 5 points, full pointiness: tips reach the radius, notches the center.
    sh.k[9] = 0.f; sh.k[3] = 5.f; sh.k[4] = 1.f;
    CHECK(mrd::TextureEval(sh, 69.f, 50.f, 0.f).a > 0.99f);  // lobe tip on +x
    CHECK(mrd::TextureEval(sh, 50.f + 19.f * std::cos(3.14159265f / 5.f),
                           50.f + 19.f * std::sin(3.14159265f / 5.f), 0.f).a < 0.01f);
    // Coverage scales the composite: half-covered -> half-way to the color.
    sh.k[3] = 0.f; sh.k[4] = 0.5f;
    sh.color_mode = 3;
    for (int c = 0; c < 3; ++c) { sh.c0[c] = 1.f; sh.c1[c] = 1.f; }
    const F4 half = mrd::TexturePixel(sh, F4{0.f, 0.f, 0.f, 1.f}, 70.f, 50.f);
    CHECK_NEAR(half.r, 0.5f, 1e-6);
    // Grid: identity plane, fade off; lines every 60 px, 6 px wide.
    mrd::TextureArgs gr;
    gr.kind = mrd::kTexGrid;
    gr.cell = 60.f;
    gr.k[0] = 1.f; gr.k[4] = 1.f; gr.k[8] = 1.f;
    gr.k[9] = 1e20f; gr.k[10] = 0.1f;
    CHECK_NEAR(mrd::TextureEval(gr, 60.f, 31.f, 0.f).a, 1.f, 1e-6);
    CHECK_NEAR(mrd::TextureEval(gr, 31.f, 29.f, 0.f).a, 0.f, 1e-6);
    gr.shx = 30.f;  // shift moves the lines
    CHECK_NEAR(mrd::TextureEval(gr, 30.f, 31.f, 0.f).a, 1.f, 1e-6);
    gr.k[8] = -1.f;  // plane behind the camera -> nothing
    CHECK(mrd::TextureEval(gr, 60.f, 31.f, 0.f).a == 0.f);
    // Perspective clouds past the horizon hold the faded limit (mid gray),
    // continuous with the fade instead of dropping to black.
    mrd::TextureArgs pc;
    pc.kind = mrd::kTexPerspective;
    pc.k[0] = 1.f; pc.k[4] = 1.f; pc.k[8] = -1.f; pc.k[10] = 1.f;
    CHECK(mrd::TextureEval(pc, 10.f, 10.f, 0.f).r == 0.5f);
    // Psyko stripes with no stripe weight passes the source luma through.
    mrd::TextureArgs ps;
    ps.kind = mrd::kTexPsykoStripes;
    ps.k[0] = 1.f; ps.k[2] = 1.f; ps.k[3] = 0.f;
    CHECK_NEAR(mrd::TextureEval(ps, 12.f, 34.f, 0.37f).r, 0.37f, 1e-6);
    // Hex tiles: full inside a tile's center, grout at the edge midpoint.
    mrd::TextureArgs tl;
    tl.kind = mrd::kTexTiles;
    tl.cell = 60.f;
    tl.k[2] = 1.f; tl.k[4] = 0.1f;
    CHECK_NEAR(mrd::TextureEval(tl, 0.f, 0.f, 0.f).r, 1.f, 1e-6);
    CHECK_NEAR(mrd::TextureEval(tl, 30.f, 0.f, 0.f).r, 0.f, 1e-6);
    // Triangles: lattice point sits on all three line families (grout).
    tl.k[2] = 2.f;
    CHECK_NEAR(mrd::TextureEval(tl, 60.f, 0.f, 0.f).r, 0.f, 1e-6);
}

void TestGather() {
    const int W = 9, H = 7;
    ImageF src(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            src.at(x, y) = PxF{0.8f, 0.1f * x, 0.05f * y, 0.5f};  // {a, r, g, b}
    auto px = [&](const mrd::GatherArgs& a, int x, int y) {
        return mrd::GatherPixel(src.cview(), a, x, y);
    };
    // Keys order floats (negatives, signed zeros, positives) monotonically.
    const float fs[6] = {-3.f, -0.5f, -0.f, 0.f, 0.25f, 7.f};
    for (int i = 0; i + 1 < 6; ++i) CHECK(mrd::GatherKey(fs[i]) < mrd::GatherKey(fs[i + 1]));
    // Directional with zero widths is the identity; a horizontal box over a
    // horizontal ramp keeps the ramp (symmetric taps) away from the edges.
    mrd::GatherArgs d;
    d.op = mrd::kGatherDirectional;
    d.p[0] = 1.f;
    d.i[0] = 3;
    const F4 id = px(d, 4, 3);
    CHECK_NEAR(id.r, src.at(4, 3).red, 1e-6);  // r*a/a: premultiplied round trip
    CHECK(id.a == src.at(4, 3).alpha);
    d.p[2] = d.p[3] = d.p[4] = d.p[5] = 2.f;  // box width 2 -> taps -1..1 full weight
    d.i[1] = 1;
    CHECK_NEAR(px(d, 4, 3).r, 0.4f, 1e-6);
    // Transparent edge: at x = 0 one of three taps is outside -> alpha 2/3.
    CHECK_NEAR(px(d, 0, 3).a, 0.8f * 2.f / 3.f, 1e-6);
    CHECK_NEAR(px(d, 0, 3).r, 0.05f, 1e-6);  // color from the inside taps only
    d.edge = mrd::WarpEdge::Hold;
    CHECK_NEAR(px(d, 0, 3).a, 0.8f, 1e-6);
    // Motion with identity start/end transforms is an exact copy.
    mrd::GatherArgs m;
    m.op = mrd::kGatherMotion;
    m.p[0] = 4.f; m.p[1] = 3.f; m.p[2] = 1.f; m.p[3] = 1.f;
    m.i[0] = 8;
    const F4 mc = px(m, 5, 2);
    CHECK_NEAR(mc.r, src.at(5, 2).red, 1e-6);
    CHECK_NEAR(mc.a, 0.8f, 1e-6);
    // Median removes an isolated speck; with alpha off the center alpha stays.
    ImageF sp(5, 5);
    for (int i = 0; i < 25; ++i) sp.px[i] = PxF{1.f, 0.2f, 0.2f, 0.2f};
    sp.at(2, 2) = PxF{0.5f, 1.f, 1.f, 1.f};
    mrd::GatherArgs md;
    md.op = mrd::kGatherMedian;
    md.i[0] = 1;
    md.edge = mrd::WarpEdge::Hold;
    const F4 mo = mrd::GatherPixel(sp.cview(), md, 2, 2);
    CHECK(mo.r == 0.2f && mo.a == 0.5f);
    md.i[2] = 1;
    CHECK(mrd::GatherPixel(sp.cview(), md, 2, 2).a == 1.f);
    // Convolve: identity matrix copies; normalized 3x3 blur of a ramp = ramp.
    mrd::GatherArgs cv;
    cv.op = mrd::kGatherConvolve;
    cv.p[12] = 1.f;
    cv.p[25] = 1.f;
    cv.i[0] = 1;
    const F4 co = px(cv, 3, 3);
    CHECK(co.r == src.at(3, 3).red && co.g == src.at(3, 3).green && co.a == 0.8f);
    for (int j = 1; j <= 3; ++j)
        for (int i = 1; i <= 3; ++i) cv.p[j * 5 + i] = 1.f;
    cv.p[25] = 1.f / 9.f;
    CHECK_NEAR(px(cv, 4, 3).r, 0.4f, 1e-6);
    CHECK_NEAR(px(cv, 4, 3).g, 0.15f, 1e-6);
    cv.i[0] = 2;  // premultiplied: uniform alpha -> same colors, alpha kept at 0.8
    CHECK_NEAR(px(cv, 4, 3).r, 0.4f, 1e-6);
    CHECK_NEAR(px(cv, 4, 3).a, 0.8f, 1e-6);
    cv.p[26] = -1.f;
    cv.i[1] = 1;  // absolute value of (0.4 - 1)
    CHECK_NEAR(px(cv, 4, 3).r, 0.6f, 1e-6);
    // Bilateral keeps a hard step (tiny tolerance) and smooths a flat area.
    ImageF st(8, 3);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 8; ++x) st.at(x, y) = PxF{1.f, x < 4 ? 0.f : 1.f, 0.f, 0.f};
    mrd::GatherArgs bl;
    bl.op = mrd::kGatherBilateral;
    bl.edge = mrd::WarpEdge::Hold;
    bl.i[0] = 2;
    bl.p[0] = 0.5f;
    bl.p[1] = 1.f / (2.f * 0.01f * 0.01f);
    CHECK_NEAR(mrd::GatherPixel(st.cview(), bl, 3, 1).r, 0.f, 1e-6);
    CHECK_NEAR(mrd::GatherPixel(st.cview(), bl, 4, 1).r, 1.f, 1e-6);
    bl.p[1] = 0.f;  // no range term -> plain spatial blur crosses the step
    const float mixed = mrd::GatherPixel(st.cview(), bl, 3, 1).r;
    CHECK(mixed > 0.1f && mixed < 0.5f);
    // Deband: a flat image stays flat without grain; show-edges marks a step.
    ImageF fl(8, 8);
    for (int i = 0; i < 64; ++i) fl.px[i] = PxF{1.f, 0.5f, 0.5f, 0.5f};
    mrd::GatherArgs db;
    db.op = mrd::kGatherDeband;
    db.edge = mrd::WarpEdge::Hold;
    db.i[0] = 3;
    db.p[0] = 0.01f;
    db.p[1] = 0.01f;
    db.i[1] = 1;
    CHECK(mrd::GatherPixel(fl.cview(), db, 4, 4).r == 0.5f);
    db.i[1] = 2;
    CHECK(mrd::GatherPixel(fl.cview(), db, 4, 4).r == 0.f);
    CHECK(mrd::GatherPixel(st.cview(), db, 3, 1).r == 1.f);

    // Defocus: one bright point on opaque black spreads into the iris shape.
    const int DW = 31, DH = 31;
    ImageF pt(DW, DH);
    for (int i = 0; i < DW * DH; ++i) pt.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
    pt.at(15, 15) = PxF{1.f, 1.f, 1.f, 1.f};
    mrd::GatherArgs df;
    df.op = mrd::kGatherDefocus;
    df.edge = mrd::WarpEdge::Hold;
    df.i[0] = 10;
    for (int c = 0; c < 4; ++c) df.p[c] = 8.f;
    df.p[6] = 1.f;
    df.p[7] = 1e30f;
    auto at = [&](const mrd::GatherArgs& g, int x, int y) { return mrd::GatherPixel(pt.cview(), g, x, y); };
    // Round aperture: inside at 7 px in any direction, outside at 9.
    CHECK(at(df, 15 - 7, 15).r > 0.f && at(df, 15, 15 - 7).r > 0.f);
    CHECK(at(df, 15 - 9, 15).r == 0.f);
    // Hexagon (vertices at 0/60/120 deg): 7.5 px reaches along a vertex
    // direction (circumradius 8) but not along an edge normal (apothem 6.9).
    df.i[1] = 6;
    CHECK(at(df, 15 - 7, 15).r > 0.f);
    CHECK(at(df, 15, 15 - 8).r == 0.f);
    // Roundness 1 turns the polygon back into a circle.
    df.p[5] = 1.f;
    CHECK(at(df, 15, 15 - 7).r > 0.f);
    // A ring kernel (inner 50%) excludes the center: the point's own pixel
    // no longer sees it.
    df.i[1] = 0;
    df.p[5] = 0.f;
    df.p[9] = 0.5f;
    CHECK(at(df, 15, 15).r == 0.f);
    CHECK(at(df, 15 - 6, 15).r > 0.f);
    // Energy: a solid disc of area A spreads 1 unit over ~A pixels.
    df.p[9] = 0.f;
    CHECK_NEAR(at(df, 15, 15).r, 1.f / (3.14159265f * 64.f), 3e-3);
    // Lights. One bright point on opaque black.
    ImageF lp(41, 41);
    for (int i = 0; i < 41 * 41; ++i) lp.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
    lp.at(25, 20) = PxF{1.f, 1.f, 1.f, 1.f};
    auto lpx = [&](const mrd::GatherArgs& g, int x, int y) { return mrd::GatherPixel(lp.cview(), g, x, y); };
    // Glint: 4 rays, step 1, 10 samples, linear taper, knee 0 at 0.5 -> the
    // point's excess 0.5 streaks at weight (1 - s/10): 5 px right = 0.25.
    mrd::GatherArgs gl;
    gl.op = mrd::kGatherGlint;
    gl.i[0] = 4;
    gl.i[1] = 10;
    gl.i[3] = 1;
    gl.p[0] = 1.f;
    gl.p[2] = 0.5f;
    gl.p[4] = 1.f;
    gl.p[5] = 1.f;
    gl.p[6] = gl.p[7] = gl.p[8] = 1.f;
    CHECK_NEAR(lpx(gl, 30, 20).r, 0.25f, 1e-4);
    CHECK_NEAR(lpx(gl, 25, 25).r, 0.25f, 1e-4);  // the downward ray
    CHECK(lpx(gl, 28, 23).r == 0.f);              // between rays: dark
    CHECK(lpx(gl, 36, 20).r == 0.f);              // past the streak length
    // Halo only (streaks tapered away): a ring at the halo radius.
    gl.p[5] = 64.f;
    gl.i[1] = 1;
    gl.p[11] = 6.f;
    gl.p[12] = 1.f;
    gl.i[2] = 64;
    CHECK(lpx(gl, 31, 20).r > 0.f);
    CHECK(lpx(gl, 28, 20).r == 0.f);
    // Rays toward a center at (20.5, 20.5): a pixel whose segment to the
    // center crosses the point gathers light; one whose segment misses does not.
    mrd::GatherArgs ry;
    ry.op = mrd::kGatherRays;
    ry.i[0] = 100;
    ry.i[1] = 1;
    ry.p[0] = 20.5f;
    ry.p[1] = 20.5f;
    ry.p[2] = 1.f;
    ry.p[3] = 0.5f;
    ry.p[5] = 1.f;
    ry.p[7] = ry.p[8] = ry.p[9] = 1.f;
    CHECK(lpx(ry, 30, 20).r > 0.f);
    CHECK(lpx(ry, 30, 25).r == 0.f);
    // Glow only drops the source: black background becomes transparent.
    ry.p[15] = 1.f;
    CHECK(lpx(ry, 30, 25).a == 0.f);

    // Damage ops with every effect off are copies of the source.
    mrd::GatherArgs fd;
    fd.op = mrd::kGatherFilmDamage;
    fd.p[2] = 1.f;
    fd.p[4] = 1.f;
    fd.p[15] = 1.f;
    fd.p[23] = 100.f;
    const F4 f0 = mrd::GatherPixel(src.cview(), fd, 4, 3);
    CHECK(f0.r == src.at(4, 3).red && f0.a == src.at(4, 3).alpha);
    mrd::GatherArgs vh;
    vh.op = mrd::kGatherVHS;
    vh.p[1] = 4.f;
    vh.p[11] = 1.f;
    vh.p[12] = 7.f;
    vh.i[0] = 1;
    CHECK_NEAR(mrd::GatherPixel(src.cview(), vh, 4, 3).r, src.at(4, 3).red, 1e-6);
    CHECK_NEAR(mrd::GatherPixel(src.cview(), vh, 4, 3).b, src.at(4, 3).blue, 1e-6);
    mrd::GatherArgs tv;
    tv.op = mrd::kGatherTVDamage;
    tv.p[1] = 7.f;
    tv.p[11] = 1.f;
    CHECK_NEAR(mrd::GatherPixel(src.cview(), tv, 4, 3).g, src.at(4, 3).green, 1e-6);
    // TV roll by a whole frame height is the identity; by one row it shifts.
    tv.p[0] = 7.f;
    CHECK_NEAR(mrd::GatherPixel(src.cview(), tv, 4, 3).g, src.at(4, 3).green, 1e-6);
    tv.p[0] = 1.f;
    CHECK_NEAR(mrd::GatherPixel(src.cview(), tv, 4, 3).g, src.at(4, 4).green, 1e-6);
    mrd::GatherArgs dd;
    dd.op = mrd::kGatherDigitalDamage;
    dd.p[4] = 4.f;
    CHECK(mrd::GatherPixel(src.cview(), dd, 5, 2).r == src.at(5, 2).red);
    // Every block pixelized: all pixels of a block read the block center.
    dd.p[0] = 1.f;
    dd.p[6] = 1.f;
    const F4 b0 = mrd::GatherPixel(src.cview(), dd, 4, 0), b1 = mrd::GatherPixel(src.cview(), dd, 7, 3);
    CHECK(b0.r == b1.r && b0.g == b1.g);
    CHECK(b0.r == src.at(5, 1).red);  // the center (6, 2) sits on a pixel corner -> (5, 1)
    // JPEG: quality 100 (unit quant steps of 1/255) is near-lossless; a flat
    // image keeps only DC, quantized within half a step at quality 90.
    mrd::GatherArgs jp;
    jp.op = mrd::kGatherJpeg;
    jp.edge = mrd::WarpEdge::Hold;
    jp.p[0] = 1.f;
    jp.p[1] = 0.f;
    jp.p[2] = jp.p[3] = jp.p[4] = 1.f;
    const F4 jq = mrd::GatherPixel(src.cview(), jp, 5, 3);
    CHECK_NEAR(jq.r, src.at(5, 3).red, 0.01);
    CHECK_NEAR(jq.g, src.at(5, 3).green, 0.01);
    ImageF flat(16, 16);
    for (int i = 0; i < 256; ++i) flat.px[i] = PxF{1.f, 0.6f, 0.4f, 0.2f};
    jp.p[1] = 20.f;  // quality 90
    const F4 jf = mrd::GatherPixel(flat.cview(), jp, 9, 9);
    CHECK_NEAR(jf.r, 0.6f, 0.01);
    CHECK_NEAR(jf.b, 0.2f, 0.01);

    // Light generators on a flat mid-gray opaque image.
    ImageF gy(31, 31);
    for (int i = 0; i < 31 * 31; ++i) gy.px[i] = PxF{1.f, 0.25f, 0.25f, 0.25f};
    auto gpx = [&](const mrd::GatherArgs& g, int x, int y) { return mrd::GatherPixel(gy.cview(), g, x, y); };
    // Lens flare with every element at zero intensity leaves the source.
    mrd::GatherArgs lf;
    lf.op = mrd::kGatherLensFlare;
    lf.p[0] = lf.p[1] = 15.5f;
    lf.p[2] = lf.p[3] = 20.f;
    lf.p[4] = 1.f;
    lf.p[5] = 5.f;
    lf.p[6] = lf.p[7] = lf.p[8] = 1.f;
    lf.p[9] = 1.f;
    lf.p[11] = lf.p[12] = lf.p[17] = 1.f;
    CHECK_NEAR(gpx(lf, 3, 3).r, 0.25f, 1e-6);
    // The glow peaks at the light: glow + 2x core = 3 x intensity added.
    lf.p[10] = 0.1f;
    CHECK_NEAR(gpx(lf, 15, 15).r, 0.25f + 0.3f, 1e-4);
    CHECK(gpx(lf, 15, 15).r > gpx(lf, 20, 15).r);
    // Spotlight: the aim point receives exactly `intensity` (ambient 0).
    mrd::GatherArgs spl;
    spl.op = mrd::kGatherSpotlight;
    spl.i[0] = 1;
    const float pz = 20.f, ax = 20.5f - 10.f, ay = 15.5f - 15.5f;
    const float d0 = std::sqrt(ax * ax + ay * ay + pz * pz);
    spl.p[0] = 10.f;
    spl.p[1] = 15.5f;
    spl.p[2] = pz;
    spl.p[3] = ax / d0;
    spl.p[4] = ay / d0;
    spl.p[5] = -pz / d0;
    spl.p[6] = std::cos(0.3f);
    spl.p[7] = std::cos(0.4f);
    spl.p[8] = 2.f;
    spl.p[9] = spl.p[10] = spl.p[11] = 1.f;
    spl.p[12] = d0;
    spl.p[29] = 2.f;
    CHECK_NEAR(gpx(spl, 20, 15).r, 0.5f, 1e-4);
    CHECK(gpx(spl, 0, 0).r == 0.f);  // outside the cone, no ambient: black
    // Hotspot centered on a pixel adds intensity x (1 + core) there.
    mrd::GatherArgs hs;
    hs.op = mrd::kGatherHotspots;
    hs.i[0] = 1;
    hs.p[0] = hs.p[1] = 15.5f;
    hs.p[2] = 4.f;
    hs.p[3] = 0.1f;
    hs.p[4] = hs.p[5] = hs.p[6] = 1.f;
    hs.p[28] = 1.f;
    CHECK_NEAR(gpx(hs, 15, 15).g, 0.25f + 0.2f, 1e-4);
    // Muzzle flash on a no-flash frame is a copy.
    mrd::GatherArgs mf;
    mf.op = mrd::kGatherMuzzleFlash;
    mf.i[1] = 0;
    CHECK(gpx(mf, 15, 15).r == 0.25f);
    // Bokeh: probability 0 is a copy; with every cell lit, the pixel at a
    // bokeh's center gains at least 0.4 x intensity (round, no rim/twinkle).
    mrd::GatherArgs bk;
    bk.op = mrd::kGatherBokeh;
    bk.p[0] = 10.f;
    bk.p[2] = 4.f;
    bk.p[7] = bk.p[8] = bk.p[9] = bk.p[10] = bk.p[11] = bk.p[12] = 1.f;
    bk.p[14] = 0.5f;
    CHECK(gpx(bk, 15, 15).r == 0.25f);
    bk.p[1] = 1.f;
    const float bcx = (1.f + mrd::Hash01(1u, 1u, 0x2C1B3C6Du)) * 10.f;
    const float bcy = (1.f + mrd::Hash01(1u, 1u, 0x297A2D39u)) * 10.f;
    CHECK(gpx(bk, (int)bcx, (int)bcy).r >= 0.25f + 0.2f - 1e-5f);
    // Star field: sky mode with no stars and no nebula is opaque black; add
    // mode with no stars is a copy.
    mrd::GatherArgs sf;
    sf.op = mrd::kGatherStarField;
    sf.p[0] = sf.p[1] = 8.f;
    sf.p[3] = 1.f;
    sf.p[5] = 1.f;
    sf.i[0] = 2;
    const F4 sky = gpx(sf, 7, 7);
    CHECK(sky.r == 0.f && sky.g == 0.f && sky.a == 1.f);
    sf.i[0] = 1;
    CHECK(gpx(sf, 7, 7).g == 0.25f);
    // Every cell lit: light only adds.
    sf.p[2] = 1.f;
    sf.p[4] = 1.f;
    CHECK(gpx(sf, 7, 7).g >= 0.25f);
    // Light leaks: a blob centered on a pixel adds its intensity (add), or
    // screens it (screen); organic 0.
    mrd::GatherArgs ll;
    ll.op = mrd::kGatherLightLeaks;
    ll.i[0] = 1;
    ll.p[0] = ll.p[1] = 15.5f;
    ll.p[2] = ll.p[3] = 4.f;
    ll.p[16] = ll.p[17] = ll.p[18] = ll.p[19] = ll.p[20] = ll.p[21] = 1.f;
    ll.p[22] = 0.5f;
    CHECK_NEAR(gpx(ll, 15, 15).r, 0.75f, 1e-5);
    ll.p[23] = 1.f;
    CHECK_NEAR(gpx(ll, 15, 15).r, 0.625f, 1e-5);
    // Flashbulbs: glow + core at the center, plus the exposure pop.
    mrd::GatherArgs fbk;
    fbk.op = mrd::kGatherFlashbulbs;
    fbk.i[0] = 1;
    fbk.p[0] = fbk.p[1] = 15.5f;
    fbk.p[2] = 4.f;
    fbk.p[3] = 0.5f;
    fbk.p[25] = fbk.p[26] = fbk.p[27] = 1.f;
    fbk.p[28] = 1.f;
    fbk.p[24] = 1.f;
    CHECK_NEAR(gpx(fbk, 15, 15).b, 0.5f + 1.f, 1e-5);
    fbk.i[0] = 0;
    fbk.p[24] = 0.f;
    CHECK(gpx(fbk, 15, 15).b == 0.25f);
    // Caustics: zero focus is magnification 1 everywhere — add mode adds
    // nothing, multiply mode scales by ambient + intensity x tint.
    mrd::GatherArgs cs;
    cs.op = mrd::kGatherCaustics;
    cs.i[0] = 8;
    cs.i[1] = 1;
    cs.p[0] = 12.f;
    cs.p[3] = 1.f;
    cs.p[4] = 8.f;
    cs.p[5] = 0.5f;
    cs.p[6] = cs.p[7] = cs.p[8] = 1.f;
    cs.p[14] = 1.f;
    CHECK_NEAR(gpx(cs, 9, 4).r, 0.25f, 1e-6);
    cs.i[1] = 2;
    cs.p[9] = 0.5f;
    CHECK_NEAR(gpx(cs, 9, 4).r, 0.25f, 1e-6);
    // With focus the light concentrates: some pixels brighten, some darken,
    // none exceed the cap.
    cs.p[2] = 2.f;
    float cmin = 1e9f, cmax = -1e9f;
    for (int yy = 0; yy < 31; ++yy)
        for (int xx = 0; xx < 31; ++xx) {
            const float v = gpx(cs, xx, yy).r;
            cmin = v < cmin ? v : cmin;
            cmax = v > cmax ? v : cmax;
        }
    CHECK(cmin < 0.25f && cmax > 0.3f && cmax <= 0.25f * (0.5f + 8.f * 0.5f) + 1e-5f);
    // Infinite zoom: one opaque copy covers everything (the front copy wins);
    // with K copies of a transparent-edged layer, smaller copies show through.
    {
        ImageF izs(16, 16), izo(16, 16);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) izs.at(x, y) = PxF{1.f, x / 16.f, 0.5f, 0.2f};
        mrd::GatherArgs iz;
        iz.op = mrd::kGatherInfiniteZoom;
        iz.edge = mrd::WarpEdge::Hold;
        iz.i[0] = 3;
        iz.p[0] = iz.p[1] = 8.f;
        iz.p[2] = std::log(0.5f);
        iz.p[3] = 0.f;
        // Front copy (k = 3, scale 1/8 about the center) of an opaque, edge-held
        // layer: the pixel reads the source at C + (p - C) * 8.
        const F4 fz = mrd::GatherPixel(izs.cview(), iz, 8, 8);
        CHECK_NEAR(fz.a, 1.f, 1e-6);
        CHECK_NEAR(fz.r, mrd::WarpSample(izs.cview(), 12.f, 12.f, mrd::WarpEdge::Hold).r, 1e-5);
        // Larger in front: the k = -3 copy (8x) reads near the center.
        iz.i[1] = 1;
        const F4 lz = mrd::GatherPixel(izs.cview(), iz, 8, 8);
        CHECK_NEAR(lz.r, mrd::WarpSample(izs.cview(), 8.f + 0.5f / 8.f, 8.f + 0.5f / 8.f, mrd::WarpEdge::Hold).r, 1e-5);
        (void)izo;
    }
    // Drops: zero amplitude is the identity; a drop pushes along the radius.
    {
        mrd::DropsWarpArgs dp;
        dp.count = 1;
        dp.cx[0] = 10.f;
        dp.cy[0] = 10.f;
        float sx = 0.f, sy = 0.f;
        mrd::MapDrops(dp, 14.5f, 10.5f, &sx, &sy);
        CHECK(sx == 14.5f && sy == 10.5f);
        dp.amp[0] = 3.f;
        dp.k = 0.3f;
        mrd::MapDrops(dp, 14.5f, 10.f, &sx, &sy);
        CHECK_NEAR(sx - 14.5f, 3.f * std::sin(4.5f * 0.3f), 1e-5);
        CHECK_NEAR(sy, 10.f, 1e-6);
    }
    // Mirror: the kept side is the identity; the mirrored side reflects.
    {
        mrd::MirrorWarpArgs mw;
        mw.px = 0.f;
        mw.py = 20.f;  // horizontal axis y = 20, mirror below it (t > 0)
        float sx = 0.f, sy = 0.f;
        mrd::MapMirror(mw, 5.f, 12.f, &sx, &sy);
        CHECK(sx == 5.f && sy == 12.f);
        mrd::MapMirror(mw, 5.f, 26.f, &sx, &sy);
        CHECK_NEAR(sx, 5.f, 1e-6);
        CHECK_NEAR(sy, 14.f, 1e-5);
        mw.stretch = 2.f;
        mrd::MapMirror(mw, 5.f, 26.f, &sx, &sy);
        CHECK_NEAR(sy, 8.f, 1e-5);
    }
    // Streaks: nothing above threshold -> copy; one sample, identity transform:
    // the pixel's own bright extract added once.
    {
        mrd::GatherArgs sk;
        sk.op = mrd::kGatherStreaks;
        sk.i[0] = 1;
        sk.p[2] = sk.p[3] = 1.f;
        sk.p[10] = 0.9f;
        sk.p[12] = 1.f;
        sk.p[13] = sk.p[14] = sk.p[15] = 1.f;
        CHECK(gpx(sk, 7, 7).r == 0.25f);
        sk.p[10] = 0.1f;  // luma 0.25 -> knee 0.15 -> color x 0.6
        CHECK_NEAR(gpx(sk, 7, 7).r, 0.25f + 0.25f * 0.6f, 1e-5);
    }
    // Sparkles: density 0 is a copy; a lit sparkle adds light only.
    {
        mrd::GatherArgs sp;
        sp.op = mrd::kGatherSparkles;
        sp.p[0] = 10.f;
        sp.p[2] = 6.f;
        sp.p[3] = 0.8f;
        sp.p[4] = 1.f;
        sp.p[6] = 1.f;
        sp.p[7] = sp.p[8] = sp.p[9] = 1.f;
        sp.p[15] = 1.5f;
        CHECK(gpx(sp, 7, 7).g == 0.25f);
        sp.p[1] = 1.f;
        float mx = 0.f;
        for (int yy = 0; yy < 31; ++yy)
            for (int xx = 0; xx < 31; ++xx) {
                const float v = gpx(sp, xx, yy).g;
                CHECK(v >= 0.25f);
                mx = v > mx ? v : mx;
            }
        CHECK(mx > 0.5f);
    }
    // Dust: density 0 is a copy; opacity 0 is a copy; one speck at full
    // opacity takes the dark color at its center.
    {
        mrd::GatherArgs du;
        du.op = mrd::kGatherDust;
        du.p[0] = 10.f;
        du.p[2] = 3.f;
        du.p[9] = 0.7f;
        du.p[10] = 1.f;
        du.i[0] = 1;
        CHECK(gpx(du, 7, 7).r == 0.25f);
        du.p[1] = 1.f;
        du.p[10] = 0.f;
        CHECK(gpx(du, 7, 7).r == 0.25f);
        du.p[10] = 1.f;
        float mn = 1.f;
        for (int yy = 0; yy < 31; ++yy)
            for (int xx = 0; xx < 31; ++xx) mn = std::min(mn, gpx(du, xx, yy).r);
        CHECK(mn < 0.05f);  // some speck centers reach the dark color (0)
    }
    // Film strip: inside the picture area with no roll/weave: the source; in
    // the margin between holes: the film base.
    {
        mrd::GatherArgs fs;
        fs.op = mrd::kGatherFilmStrip;
        fs.edge = mrd::WarpEdge::Hold;
        fs.p[0] = 31.f;
        fs.p[1] = 31.f;
        fs.p[2] = 4.f;
        fs.p[3] = 2.f;
        fs.p[4] = 3.f;
        fs.p[5] = 8.f;
        fs.p[6] = 0.5f;
        fs.p[11] = fs.p[12] = fs.p[13] = 0.1f;
        fs.p[17] = 0.7f;
        fs.i[0] = 2;
        fs.p[14] = fs.p[15] = fs.p[16] = 1.f;
        CHECK(gpx(fs, 15, 15).g == 0.25f);
        CHECK_NEAR(gpx(fs, 1, 0).g, 0.1f, 1e-6);   // margin, off the hole column
        CHECK_NEAR(gpx(fs, 1, 3).g, 1.f, 1e-6);    // hole center (y 3.5 of pitch 8)
    }
    // Grunge with every amount 0 is a copy; film burn with everything off too.
    {
        mrd::GatherArgs gr;
        gr.op = mrd::kGatherGrunge;
        gr.p[0] = gr.p[7] = gr.p[9] = gr.p[13] = 10.f;
        CHECK(gpx(gr, 7, 7).g == 0.25f);
        mrd::GatherArgs fb2;
        fb2.op = mrd::kGatherFilmBurn;
        fb2.p[0] = fb2.p[1] = 31.f;
        fb2.i[0] = 3;
        CHECK(gpx(fb2, 15, 15).g == 0.25f);
    }
    // Laser: head at 0 (not fired) is a copy; a bolt covering the segment
    // lights a pixel on it by glow + core.
    {
        mrd::GatherArgs lz;
        lz.op = mrd::kGatherLaser;
        lz.p[0] = 2.5f;
        lz.p[1] = 15.5f;
        lz.p[2] = 28.5f;
        lz.p[3] = 15.5f;
        lz.p[5] = 1.f;
        lz.p[6] = 1.f;
        lz.p[7] = 3.f;
        lz.p[8] = 0.5f;
        lz.p[9] = lz.p[10] = lz.p[11] = 1.f;
        lz.p[12] = 1.f;
        lz.p[13] = 0.25f;
        CHECK(gpx(lz, 15, 15).r == 0.25f);
        lz.p[4] = 1.f;
        CHECK_NEAR(gpx(lz, 15, 15).r, 0.25f + 0.5f + 0.25f, 1e-5);
        // Zap with zero amplitude: a straight bolt. A pixel on it glows by
        // intensity x brightness (0.7..1); far away or outside the visible
        // window it is a copy.
        mrd::GatherArgs zz;
        zz.op = mrd::kGatherZap;
        zz.i[0] = 2;
        zz.i[1] = 1;
        zz.i[2] = 3;
        zz.p[0] = 2.5f;
        zz.p[1] = 15.5f;
        zz.p[2] = 28.5f;
        zz.p[3] = 15.5f;
        zz.p[19] = 10.f;
        zz.p[21] = 0.5f;
        zz.p[22] = 1.f;
        zz.p[24] = 0.5f;
        zz.p[25] = zz.p[26] = zz.p[27] = 1.f;
        zz.p[30] = 1.f;
        zz.p[31] = 0.5f;
        const float zr = gpx(zz, 15, 15).r;
        CHECK(zr >= 0.25f + 0.5f * 0.7f - 1e-5f && zr <= 0.25f + 0.5f + 1e-5f);
        CHECK_NEAR(gpx(zz, 15, 2).r, 0.25f, 1e-5);
        zz.p[30] = 0.f;
        CHECK_NEAR(gpx(zz, 15, 15).r, 0.25f, 1e-6);
        // Film look: a neutral grade is an identity, Strength 0 an exact copy,
        // +1 stop doubles, a full vignette darkens the corner more than the
        // center.
        mrd::GatherArgs fl;
        fl.op = mrd::kGatherFilmLook;
        fl.p[0] = fl.p[1] = 32.f;
        fl.p[10] = 1.f;
        fl.p[11] = 1.f;
        fl.p[12] = 0.4f;
        fl.p[15] = 1.f;
        fl.p[16] = fl.p[17] = fl.p[18] = 1.f;
        fl.p[28] = 1.f;
        CHECK_NEAR(gpx(fl, 7, 9).r, 0.25f, 1e-6);
        fl.p[28] = 0.f;
        fl.p[10] = 2.f;
        CHECK(gpx(fl, 7, 9).r == 0.25f);
        fl.p[28] = 1.f;
        CHECK_NEAR(gpx(fl, 7, 9).g, 0.5f, 1e-6);
        fl.p[10] = 1.f;
        fl.p[23] = 1.f;
        fl.p[24] = 0.f;
        fl.p[25] = 1.f;
        CHECK(gpx(fl, 0, 0).b < gpx(fl, 15, 15).b);
        // Sensor grain: zero amount is an exact copy; otherwise zero-mean
        // noise that varies per pixel.
        mrd::GatherArgs sg;
        sg.op = mrd::kGatherSensorGrain;
        sg.p[1] = 1.f;
        sg.p[2] = sg.p[3] = sg.p[4] = 1.f;
        sg.p[5] = sg.p[6] = sg.p[7] = 1.f;
        sg.p[9] = sg.p[10] = sg.p[11] = 1.f;
        CHECK(gpx(sg, 4, 4).r == 0.25f);
        sg.p[0] = 0.2f;
        sg.p[8] = 0.5f;
        double gm = 0.0;
        for (int yy = 0; yy < 31; ++yy)
            for (int xx = 0; xx < 31; ++xx) gm += gpx(sg, xx, yy).g - 0.25f;
        CHECK(std::fabs(gm / (31.0 * 31.0)) < 0.02);
        CHECK(gpx(sg, 4, 4).r != gpx(sg, 9, 4).r);
        // Paint strokes: Mix 0 is an exact copy; on a flat field (no bristles,
        // no variation) every stroke carries the same color.
        mrd::GatherArgs pt;
        pt.op = mrd::kGatherPaint;
        pt.p[0] = 6.f;
        pt.p[1] = 10.f;
        pt.p[2] = 4.f;
        pt.p[3] = 1.f;
        pt.p[9] = 3.f;
        pt.p[22] = 1.5f;
        CHECK(gpx(pt, 12, 12).g == 0.25f);
        pt.p[21] = 1.f;
        CHECK_NEAR(gpx(pt, 12, 12).g, 0.25f, 1e-6);
        CHECK_NEAR(gpx(pt, 20, 7).b, 0.25f, 1e-6);
        // Gradient ramp: black -> white from (0.5, 15.5) to (30.5, 15.5).
        mrd::GatherArgs gr;
        gr.op = mrd::kGatherRamp;
        gr.i[0] = 1;
        gr.i[1] = 2;
        gr.i[2] = 1;
        gr.p[0] = 0.5f;
        gr.p[1] = 15.5f;
        gr.p[2] = 30.5f;
        gr.p[3] = 15.5f;
        gr.p[7] = 0.f;
        gr.p[8] = gr.p[9] = gr.p[10] = 1.f;
        gr.p[11] = 1.f;
        gr.p[28] = 1.f;
        CHECK_NEAR(gpx(gr, 15, 3).r, 0.5f, 1e-6);  // linear: t = 0.5 at x 15.5, any row
        CHECK_NEAR(gpx(gr, 0, 15).g, 0.f, 1e-6);
        gr.i[0] = 2;                              // radial from the start
        CHECK_NEAR(gpx(gr, 0, 30).b, 0.5f, 1e-6);
        gr.i[0] = 4;                              // reflected: symmetric about the start
        gr.p[0] = 15.5f;
        gr.p[2] = 25.5f;
        CHECK_NEAR(gpx(gr, 10, 4).r, gpx(gr, 20, 4).r, 1e-6);
        gr.i[0] = 1;                              // repeat: t = 1.5 -> 0.5
        gr.i[3] = 1;
        CHECK_NEAR(gpx(gr, 30, 4).r, 0.5f, 1e-6);
        gr.p[28] = 0.f;                           // opacity 0: the source
        CHECK(gpx(gr, 30, 4).r == 0.25f);
        // Prism with zero shift and a big clear center: a copy.
        mrd::GatherArgs pz;
        pz.op = mrd::kGatherPrismLens;
        pz.p[0] = pz.p[1] = 15.5f;
        pz.p[2] = 100.f;
        pz.p[7] = 1.f;
        pz.i[0] = 3;
        CHECK(gpx(pz, 3, 3).g == 0.25f);
    }
    // Static grain: zero amplitude is a copy; noise averages to ~0 and
    // differs per pixel and per salt (frame).
    mrd::ColorOpArgs sg;
    sg.op = mrd::kOpStaticGrain;
    const F4 base{0.5f, 0.5f, 0.5f, 1.f};
    CHECK(mrd::ColorOp(sg, base, 3.5f, 2.5f).r == 0.5f);
    sg.p[0] = 0.2f;
    sg.p[1] = 0.2f;
    double sum = 0.0;
    for (int yy = 0; yy < 64; ++yy)
        for (int xx = 0; xx < 64; ++xx) sum += mrd::ColorOp(sg, base, xx + 0.5f, yy + 0.5f).g - 0.5f;
    CHECK(std::fabs(sum / 4096.0) < 0.01);
    const float g1 = mrd::ColorOp(sg, base, 3.5f, 2.5f).g;
    sg.salt = 7919u;
    CHECK(mrd::ColorOp(sg, base, 3.5f, 2.5f).g != g1);
}

void TestChanBlur() {
    const int W = 12, H = 9;
    ImageF src(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            src.at(x, y) = PxF{1.f, 0.05f * x, 0.4f + 0.02f * y, 0.3f};  // {a, r, g, b}
    auto run = [&](mrd::ChanBlurArgs a) {
        mrd::ChanBlurRender(src.cview(), out.view(), a);
    };
    // Zero widths, no transforms: exact copy.
    mrd::ChanBlurArgs a;
    run(a);
    bool exact = true;
    for (int i = 0; i < W * H; ++i) exact = exact && out.px[i].red == src.px[i].red && out.px[i].green == src.px[i].green;
    CHECK(exact);
    // A horizontal ramp stays a ramp under a symmetric blur away from the
    // edges (Hold edges); a per-channel width leaves the other channels alone.
    a.edge = mrd::WarpEdge::Hold;
    a.wx[0] = 3.f;
    a.rx = mrd::BlurSupportRadius(3.f, mrd::BlurFilter::Gauss);
    run(a);
    CHECK_NEAR(out.at(6, 4).red, 0.3f, 1e-6);
    CHECK(out.at(6, 4).green == src.at(6, 4).green);
    // Transparent edges: an opaque layer's blurred alpha fades at the border.
    a.edge = mrd::WarpEdge::Transparent;
    a.wx[3] = 4.f;
    a.rx = mrd::BlurSupportRadius(4.f, mrd::BlurFilter::Gauss);
    run(a);
    CHECK(out.at(0, 4).alpha < 0.8f && out.at(0, 4).alpha > 0.4f);
    CHECK_NEAR(out.at(6, 4).alpha, 1.f, 5e-3);  // gaussian tail reaches one tap past x = 11
    // YCbCr round trip (no blur, unit scales) and chroma scale 0 -> gray.
    mrd::ChanBlurArgs c;
    c.pre = mrd::kCbPreYCbCr;
    c.post = mrd::kCbPostRGB;
    run(c);
    CHECK_NEAR(out.at(5, 5).red, src.at(5, 5).red, 1e-6);
    CHECK_NEAR(out.at(5, 5).green, src.at(5, 5).green, 1e-6);
    CHECK_NEAR(out.at(5, 5).blue, src.at(5, 5).blue, 1e-6);
    c.q[1] = 0.f;
    run(c);
    const float y55 = 0.2126f * src.at(5, 5).red + 0.7152f * src.at(5, 5).green + 0.0722f * src.at(5, 5).blue;
    CHECK_NEAR(out.at(5, 5).red, y55, 1e-6);
    CHECK_NEAR(out.at(5, 5).blue, y55, 1e-6);
    // Soft focus with Mix 0 and no bloom returns the original.
    mrd::ChanBlurArgs f;
    f.pre = mrd::kCbPrePremultiply;
    f.post = mrd::kCbPostUnpremultiply;
    f.combine = mrd::kCbCombineSoftFocus;
    f.edge = mrd::WarpEdge::Hold;
    for (int k = 0; k < 4; ++k) f.wx[k] = f.wy[k] = 4.f;
    f.rx = f.ry = mrd::BlurSupportRadius(4.f, mrd::BlurFilter::Gauss);
    f.q[2] = 0.f;
    f.q[3] = 1.f;
    run(f);
    CHECK(out.at(4, 4).red == src.at(4, 4).red && out.at(4, 4).alpha == 1.f);
    // Bloom adds the blurred color where luma clears the threshold.
    f.q[3] = 0.f;
    f.q[4] = 1.f;
    run(f);
    CHECK(out.at(4, 4).red > src.at(4, 4).red);
}

void TestGlowFx() {
    // Soft knee: continuous at both ends; soft 0 = plain (c - thr)+.
    CHECK_NEAR(mrd::GlowKnee(0.7f, 0.6f, 0.1f), 0.1f, 1e-6);
    CHECK(mrd::GlowKnee(0.5f, 0.6f, 0.1f) == 0.f);
    CHECK_NEAR(mrd::GlowKnee(0.9f, 0.6f, 0.f), 0.3f, 1e-6);
    CHECK(mrd::GlowKnee(0.6f, 0.6f, 0.1f) > 0.f && mrd::GlowKnee(0.6f, 0.6f, 0.1f) < 0.05f);
    // A single white pixel on opaque black: the glow spreads to its
    // neighborhood and past the layer (transparent outside).
    // Band pass: a flat field has no band -> exactly the gray level; a
    // single bright dot rises above it.
    {
        ImageF fl(41, 41), fo(41, 41);
        for (int i = 0; i < 41 * 41; ++i) fl.px[i] = PxF{1.f, 0.3f, 0.3f, 0.3f};
        mrd::GlowFxArgs bp;
        bp.extract = mrd::kGxMask;
        bp.e[0] = -1.f;
        bp.e[1] = 0.f;
        bp.e[6] = 1.f;
        const float n1[4] = {2.f, 2.f, 2.f, 2.f}, n2[4] = {8.f, 8.f, 8.f, 8.f};
        mrd::GlowSetScale(bp, 0, n1, n1, 1.f);
        mrd::GlowSetScale(bp, 1, n2, n2, -1.f);
        bp.nscales = 2;
        bp.composite = mrd::kGcBandPass;
        bp.c[0] = 4.f;
        bp.c[1] = 0.5f;
        bp.c[2] = 1.f;
        mrd::GlowFxRender(fl.cview(), fo.view(), bp);
        CHECK_NEAR(fo.at(20, 20).green, 0.5f, 1e-5);
        CHECK(fo.at(20, 20).alpha == 1.f);
        fl.at(20, 20) = PxF{1.f, 1.f, 1.f, 1.f};
        mrd::GlowFxRender(fl.cview(), fo.view(), bp);
        CHECK(fo.at(20, 20).green > 0.6f);
    }
    const int W = 15, H = 11;
    ImageF src(W, H), out(W, H);
    for (int i = 0; i < W * H; ++i) src.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
    src.at(7, 5) = PxF{1.f, 1.f, 1.f, 1.f};
    mrd::GlowFxArgs a;
    a.e[0] = 0.5f;
    a.e[1] = 0.f;
    a.e[2] = 1.f;
    for (int c = 0; c < 4; ++c) a.wx[0][c] = a.wy[0][c] = 4.f;
    a.rxs[0] = a.rys[0] = a.rx = a.ry = mrd::BlurSupportRadius(4.f, mrd::BlurFilter::Gauss);
    a.c[0] = 4.f;
    mrd::GlowFxRender(src.cview(), out.view(), a);
    CHECK(out.at(9, 5).red > 0.01f);             // glow reaches 2 px away
    CHECK(out.at(9, 5).red == out.at(5, 5).red);  // symmetric
    CHECK(out.at(0, 0).alpha == 1.f);            // opaque layer stays opaque
    // DoG with equal scales cancels: the output is the source.
    mrd::GlowFxArgs d = a;
    for (int c = 0; c < 4; ++c) d.wx[1][c] = d.wy[1][c] = 4.f;
    d.rxs[1] = d.rys[1] = d.rxs[0];
    d.g[1] = -1.f;
    d.nscales = 2;
    mrd::GlowFxRender(src.cview(), out.view(), d);
    CHECK_NEAR(out.at(9, 5).red, 0.f, 1e-6);
    CHECK_NEAR(out.at(7, 5).red, 1.f, 1e-6);
    // Darks: a black pixel at threshold 0.5 is fully dark, a light one not;
    // Darken scales the source by (1 - darkness * glow).
    ImageF g(5, 1);
    for (int x = 0; x < 5; ++x) g.at(x, 0) = PxF{1.f, 0.8f, 0.8f, 0.8f};
    g.at(0, 0) = PxF{1.f, 0.f, 0.f, 0.f};
    mrd::GlowFxArgs k;
    k.extract = mrd::kGxDarks;
    k.e[0] = 0.5f;
    const F4 e0 = mrd::GlowExtractPixel(g.cview(), k, 0, 0);
    CHECK(e0.r == 1.f && e0.a == 1.f);
    CHECK(mrd::GlowExtractPixel(g.cview(), k, 2, 0).r == 0.f);
    k.composite = mrd::kGcDarken;
    k.c[0] = 0.5f;
    const F4 dk = mrd::GlowCompositePixel(g.cview(), k, F4{1.f, 1.f, 1.f, 1.f}, 2, 0);
    CHECK_NEAR(dk.r, 0.4f, 1e-6);
    CHECK_NEAR(dk.a, 1.f, 1e-6);
    // Add with no glow is the source (premultiplied round trip).
    k.composite = mrd::kGcAdd;
    k.c[0] = 1.f;
    const F4 ad = mrd::GlowCompositePixel(g.cview(), k, F4{}, 3, 0);
    CHECK_NEAR(ad.r, 0.8f, 1e-6);
    // Edges: a flat area has no edge; a step does.
    k.extract = mrd::kGxEdges;
    k.e[0] = 0.f;
    k.e[2] = 1.f;
    CHECK(mrd::GlowExtractPixel(g.cview(), k, 3, 0).a == 0.f);
    CHECK(mrd::GlowExtractPixel(g.cview(), k, 1, 0).a > 0.1f);
    // Pyramid path: a wide scale (width 96 -> f = 2 .. ) approximates the
    // direct full-resolution blur closely, and results do not depend on where
    // the output window starts (blocks align to layer coordinates).
    {
        const int PW = 200, PH = 40;
        ImageF ps(PW, PH), po(PW, PH), pd(PW, PH);
        for (int i = 0; i < PW * PH; ++i) ps.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
        for (int y = 15; y < 25; ++y)
            for (int x = 95; x < 105; ++x) ps.at(x, y) = PxF{1.f, 1.f, 1.f, 1.f};
        mrd::GlowFxArgs pa;
        pa.e[0] = 0.5f;
        pa.e[2] = 1.f;
        pa.c[0] = 20.f;
        const float w96[4] = {96.f, 96.f, 96.f, 96.f};
        mrd::GlowSetScale(pa, 0, w96, w96, 1.f);
        CHECK(pa.pf[0] >= 2);
        // Reference: the same Gaussian done directly (pf forced to 1).
        mrd::GlowFxArgs da = pa;
        da.pf[0] = 1;
        for (int c = 0; c < 4; ++c) da.wx[0][c] = da.wy[0][c] = 96.f;
        da.rxs[0] = da.rys[0] = mrd::BlurSupportRadius(96.f, mrd::BlurFilter::Gauss);
        da.rx = da.rxs[0];
        da.ry = da.rys[0];
        mrd::GlowFxRender(ps.cview(), po.view(), pa);
        mrd::GlowFxRender(ps.cview(), pd.view(), da);
        float maxd = 0.f, peak = 0.f;
        for (int i = 0; i < PW * PH; ++i) {
            maxd = std::max(maxd, std::fabs(po.px[i].red - pd.px[i].red));
            peak = std::max(peak, pd.px[i].red);
        }
        CHECK(peak > 0.05f);
        CHECK(maxd < 0.03f * peak + 1e-4f);  // within 3% of the glow's peak
        // Window independence: rendering the right half alone (dst(0,0) at
        // layer x = 100) equals the full render's right half.
        ImageF half(100, PH);
        mrd::GlowFxArgs hb = pa;
        hb.layer_x0 = 100.f;
        hb.origin_x = 100;
        mrd::GlowFxRender(ps.cview(), half.view(), hb);
        bool same = true;
        for (int y = 0; y < PH; ++y)
            for (int x = 0; x < 100; ++x) same = same && half.at(x, y).red == po.at(x + 100, y).red;
        CHECK(same);
    }
    // Edge flash: Front (a mid-gray opaque block, x 10..19) over Back (dark,
    // with a bright strip at x 22..23). Flashes 0: exactly Front over Back.
    {
        const int FW = 32, FH = 9;
        ImageF fr(FW, FH), bk(FW, FH), o(FW, FH);
        for (int y = 0; y < FH; ++y)
            for (int x = 0; x < FW; ++x) {
                fr.at(x, y) = x >= 10 && x < 20 ? PxF{1.f, 0.4f, 0.4f, 0.4f} : PxF{0.f, 0.f, 0.f, 0.f};
                bk.at(x, y) = x == 22 || x == 23 ? PxF{1.f, 1.f, 1.f, 1.f} : PxF{1.f, 0.1f, 0.1f, 0.1f};
            }
        mrd::GlowFxArgs f;
        f.e[0] = 0.5f;
        f.e[2] = 1.f;
        f.flash = 1;
        f.has_depth = 1;
        f.nscales = 2;
        const float w4[4] = {4.f, 4.f, 4.f, 4.f};
        mrd::GlowSetScale(f, 0, w4, w4, 0.f);
        mrd::GlowSetScale(f, 1, w4, w4, 0.f);
        mrd::GlowFxRender(fr.cview(), bk.cview(), o.view(), f);
        CHECK_NEAR(o.at(12, 4).red, 0.4f, 1e-6);  // front
        CHECK_NEAR(o.at(5, 4).red, 0.1f, 1e-6);   // back
        CHECK_NEAR(o.at(22, 4).red, 1.f, 1e-6);
        // Back Flash: the strip's light reaches the Front's right edge, not its middle.
        f.g[1] = 4.f;
        mrd::GlowFxRender(fr.cview(), bk.cview(), o.view(), f);
        CHECK(o.at(19, 4).red > 0.45f);
        CHECK_NEAR(o.at(12, 4).red, 0.4f, 1e-4);
        CHECK_NEAR(o.at(5, 4).red, 0.1f, 1e-6);  // back glow never lands on the back
        // Front Flash: a bright front glows out onto the back beside it, not over itself.
        for (int y = 0; y < FH; ++y)
            for (int x = 10; x < 20; ++x) fr.at(x, y) = PxF{1.f, 1.f, 1.f, 1.f};
        f.g[0] = 4.f;
        f.g[1] = 0.f;
        mrd::GlowFxRender(fr.cview(), bk.cview(), o.view(), f);
        CHECK(o.at(8, 4).red > 0.2f);
        CHECK_NEAR(o.at(14, 4).red, 1.f, 1e-6);
        // No Back: the Front alone plus its flash past its edges (transparent there).
        mrd::GlowFxArgs nb = f;
        nb.has_depth = 0;
        mrd::GlowFxRender(fr.cview(), mrd::ConstView<PxF>{}, o.view(), nb);
        CHECK(o.at(8, 4).alpha > 0.f && o.at(0, 4).alpha < o.at(8, 4).alpha);
    }
    // Depth slices (Z glow): the slices' hats sum to 1, so equal widths and
    // weights on every slice reproduce the plain one-scale glow; a slice
    // weighted 0 drops exactly the sources at its depth.
    {
        const int ZW = 31, ZH = 21;
        ImageF zs(ZW, ZH), zd(ZW, ZH), o1(ZW, ZH), o2(ZW, ZH);
        for (int i = 0; i < ZW * ZH; ++i) {
            zs.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
            zd.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
        }
        zs.at(8, 10) = PxF{1.f, 1.f, 1.f, 1.f};   // near dot (depth black)
        zs.at(22, 10) = PxF{1.f, 1.f, 1.f, 1.f};  // far dot (depth white)
        for (int y = 0; y < ZH; ++y)
            for (int x = 16; x < ZW; ++x) zd.at(x, y) = PxF{1.f, 1.f, 1.f, 1.f};
        mrd::GlowFxArgs p;
        p.e[0] = 0.5f;
        p.e[2] = 1.f;
        p.c[0] = 4.f;
        const float w3[4] = {3.f, 3.f, 3.f, 3.f};
        mrd::GlowSetScale(p, 0, w3, w3, 1.f);
        mrd::GlowFxRender(zs.cview(), o1.view(), p);
        mrd::GlowFxArgs z = p;
        z.zlayers = z.nscales = 3;
        for (int s = 0; s < 3; ++s) mrd::GlowSetScale(z, s, w3, w3, 1.f);
        z.has_depth = 1;
        mrd::GlowFxRender(zs.cview(), zd.cview(), o2.view(), z);
        float md = 0.f;
        for (int i = 0; i < ZW * ZH; ++i) md = std::max(md, std::fabs(o1.px[i].red - o2.px[i].red));
        CHECK(md < 1e-5f);
        CHECK(o1.at(10, 10).red > 0.05f && o1.at(24, 10).red > 0.05f);
        // Far slice off: the far dot keeps only itself; the near glow stays.
        z.g[2] = 0.f;
        mrd::GlowFxRender(zs.cview(), zd.cview(), o2.view(), z);
        CHECK_NEAR(o2.at(24, 10).red, 0.f, 1e-6);
        CHECK_NEAR(o2.at(22, 10).red, 1.f, 1e-6);
        CHECK_NEAR(o2.at(10, 10).red, o1.at(10, 10).red, 1e-6);
        // White Is Near swaps them.
        z.depth_invert = 1;
        mrd::GlowFxRender(zs.cview(), zd.cview(), o2.view(), z);
        CHECK_NEAR(o2.at(10, 10).red, 0.f, 1e-6);
        CHECK_NEAR(o2.at(24, 10).red, o1.at(24, 10).red, 1e-6);
        // Near / Far Depth map the depth range: 0.5 in [0.25, 0.75] -> 0.5;
        // below Near clamps to 0.
        ImageF gd(1, 1);
        gd.at(0, 0) = PxF{1.f, 0.5f, 0.5f, 0.5f};
        mrd::GlowFxArgs m;
        m.has_depth = 1;
        m.znear = 0.25f;
        m.zfar = 0.75f;
        CHECK_NEAR(mrd::GlowDepthT(gd.cview(), gd.cview(), m, 0, 0), 0.5f, 1e-5);
        m.znear = 0.6f;
        m.zfar = 0.9f;
        CHECK(mrd::GlowDepthT(gd.cview(), gd.cview(), m, 0, 0) == 0.f);
        CHECK_NEAR(mrd::GlowZHat(0.25f, 3, 0), 0.5f, 1e-6);
        CHECK_NEAR(mrd::GlowZHat(0.25f, 3, 1), 0.5f, 1e-6);
        CHECK(mrd::GlowZHat(0.25f, 3, 2) == 0.f);
        // Window independence with the depth layer offset like the source.
        ImageF part(15, ZH);
        mrd::GlowFxArgs zp = z;
        zp.layer_x0 = 16.f;
        zp.origin_x = 16;
        zp.origin2_x = 16;
        mrd::GlowFxRender(zs.cview(), zd.cview(), part.view(), zp);
        mrd::GlowFxRender(zs.cview(), zd.cview(), o2.view(), z);
        bool same = true;
        for (int y = 0; y < ZH; ++y)
            for (int x = 0; x < 15; ++x) same = same && part.at(x, y).red == o2.at(x + 16, y).red;
        CHECK(same);
    }
}

void TestRelief() {
    const int W = 24, H = 20;
    ImageF flat(W, H), ramp(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            flat.at(x, y) = PxF{1.f, 0.6f, 0.4f, 0.2f};
            const float v = 0.2f + 0.02f * x;  // brighter to the right
            ramp.at(x, y) = PxF{1.f, v, v, v};
        }
    mrd::ReliefArgs a;
    a.r = 3;
    a.wx = a.wy = 3.f;
    a.gx = a.gy = 4.f;
    a.origin_x = a.origin_y = 0;
    a.ambient = 0.3f;
    auto run = [&](const ImageF& src) { mrd::ReliefRender(src.cview(), mrd::ConstView<PxF>{}, out.view(), a); };
    // A flat relief keeps the source exactly (interior: the layer edge emboss
    // stays within blur reach + 1 of the border), in every mode.
    for (int mode = 1; mode <= 4; ++mode) {
        a.mode = mode;
        a.ks = 1.f;
        a.shin = 20.f;
        a.spec_flat = std::pow(a.hz, a.shin);
        a.disp = 5.f;
        a.kr = 0.7f;
        a.kb = 1.3f;
        run(flat);
        CHECK_NEAR(out.at(12, 10).red, 0.6f, 1e-5);
        CHECK_NEAR(out.at(12, 10).blue, 0.2f, 1e-5);
        CHECK_NEAR(out.at(12, 10).alpha, 1.f, 1e-6);
    }
    // Gray relief of a flat surface is mid-gray.
    a.mode = mrd::kReliefEmboss;
    a.gray = 1;
    run(flat);
    CHECK_NEAR(out.at(12, 10).green, 0.5f, 1e-5);
    a.gray = 0;
    // A ramp rising to the right faces left: lit from the left it brightens,
    // from the right it darkens.
    const float el = 0.6f;
    a.lx = -std::cos(el);
    a.ly = 0.f;
    a.lz = std::sin(el);
    run(ramp);
    const float lit = out.at(12, 10).red;
    a.lx = std::cos(el);
    run(ramp);
    const float shadowed = out.at(12, 10).red;
    CHECK(lit > ramp.at(12, 10).red + 0.01f);
    CHECK(shadowed < ramp.at(12, 10).red - 0.01f);
    // Distort with zero offset is the plain emboss; with an offset it reads
    // along the normal (tilted left -> reads the darker pixels to the left).
    a.mode = mrd::kReliefDistort;
    a.disp = 0.f;
    run(ramp);
    CHECK_NEAR(out.at(12, 10).red, shadowed, 1e-6);
    a.disp = 4.f;
    run(ramp);
    CHECK(out.at(12, 10).red < shadowed);
    // A separate Bumps layer drives the relief: flat source + ramp bumps.
    a.mode = mrd::kReliefEmboss;
    a.has_bumps = 1;
    mrd::ReliefRender(flat.cview(), ramp.cview(), out.view(), a);
    CHECK(out.at(12, 10).red < 0.6f - 0.01f);
    // Lens modes with zero offset are exact (chroma: Y/Cb/Cr round trip),
    // and a noise lens displaces a ramp only when Refraction is on.
    {
        ImageF col(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) col.at(x, y) = PxF{1.f, 0.1f + 0.03f * x, 0.5f, 0.9f - 0.02f * y};
        mrd::ReliefArgs d;
        d.ambient = 1.f;
        d.gx = d.gy = 4.f;
        d.disp = 0.f;
        for (int mode : {mrd::kReliefChroma, mrd::kReliefLensBlur}) {
            d.mode = mode;
            mrd::ReliefRender(col.cview(), ramp.cview(), out.view(), d);
            CHECK_NEAR(out.at(9, 7).red, col.at(9, 7).red, 1e-5);
            CHECK_NEAR(out.at(9, 7).blue, col.at(9, 7).blue, 1e-5);
        }
        d.mode = mrd::kReliefDistort;
        d.lens_noise = 1;
        d.noise_cell = 6.f;
        d.noise_oct = 2;
        d.gx = d.gy = 20.f;
        mrd::ReliefRender(col.cview(), mrd::ConstView<PxF>{}, out.view(), d);
        CHECK(out.at(9, 7).red == col.at(9, 7).red);
        d.disp = 3.f;
        mrd::ReliefRender(col.cview(), mrd::ConstView<PxF>{}, out.view(), d);
        float moved = 0.f;
        for (int y = 3; y < H - 3; ++y)
            for (int x = 3; x < W - 3; ++x) moved = std::max(moved, std::fabs(out.at(x, y).red - col.at(x, y).red));
        CHECK(moved > 0.01f);
    }
    // Edges: flat is black; a vertical step gives a slope only across it —
    // directional edges along y keep it, along x reject it; double edges are
    // zero on the step's center line and positive beside it.
    {
        ImageF st(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float v = x < W / 2 ? 0.2f : 0.8f;
                st.at(x, y) = PxF{1.f, v, v, v};
            }
        mrd::ReliefArgs eg;
        eg.mode = mrd::kReliefEdges;
        eg.bd = 2;
        eg.r = 2;
        eg.wx = eg.wy = 2.f;
        eg.gx = eg.gy = 0.5f;
        eg.edge_gain = 1.f;
        eg.ink[0] = eg.ink[1] = eg.ink[2] = 1.f;
        eg.edge_kind = 2;
        eg.cs[0] = 0.f;
        eg.sn[0] = 1.f;  // edges running along y
        mrd::ReliefRender(flat.cview(), mrd::ConstView<PxF>{}, out.view(), eg);
        CHECK(out.at(12, 10).red == 0.f);
        mrd::ReliefRender(st.cview(), mrd::ConstView<PxF>{}, out.view(), eg);
        const float along = out.at(W / 2, 10).red;
        CHECK(along > 0.05f);
        eg.cs[0] = 1.f;
        eg.sn[0] = 0.f;  // along x: the step is rejected
        mrd::ReliefRender(st.cview(), mrd::ConstView<PxF>{}, out.view(), eg);
        CHECK(out.at(W / 2, 10).red < 1e-4f);
        eg.edge_kind = 1;
        eg.r = 9;
        eg.wx = eg.wy = 6.f;  // sigma 3: the strands sit ~sigma either side
        mrd::ReliefRender(st.cview(), mrd::ConstView<PxF>{}, out.view(), eg);
        const float mid = out.at(W / 2, 10).red + out.at(W / 2 - 1, 10).red;
        const float side = out.at(W / 2 + 2, 10).red + out.at(W / 2 - 3, 10).red;
        CHECK(side > mid);
    }
    // Matte: identity levels keep the alpha; a choke above the value clears
    // it; invert flips; fog: linear ramp between near and far.
    {
        ImageF half(W, H);
        for (int i = 0; i < W * H; ++i) half.px[i] = PxF{0.6f, 0.2f, 0.5f, 0.9f};
        mrd::ReliefArgs mt;
        mt.mode = mrd::kReliefMatte;
        mt.lo[0] = 0.f;
        mt.hi[0] = 1.f;
        mrd::ReliefRender(half.cview(), mrd::ConstView<PxF>{}, out.view(), mt);
        CHECK_NEAR(out.at(12, 10).alpha, 0.6f, 1e-6);
        CHECK(out.at(12, 10).green == 0.5f);
        mt.lo[0] = 0.7f;
        mt.hi[0] = 0.8f;
        mrd::ReliefRender(half.cview(), mrd::ConstView<PxF>{}, out.view(), mt);
        CHECK(out.at(12, 10).alpha == 0.f);
        mt.matte_invert = 1;
        mrd::ReliefRender(half.cview(), mrd::ConstView<PxF>{}, out.view(), mt);
        CHECK(out.at(12, 10).alpha == 1.f);
        mrd::ReliefArgs fg;
        fg.mode = mrd::kReliefFog;
        fg.ink[0] = fg.ink[1] = fg.ink[2] = 1.f;
        fg.fog_near = 0.2f;
        fg.fog_far = 0.6f;
        // Depth = the ramp's luma 0.2 + 0.02 x: x = 10 -> 0.4 -> half fog.
        mrd::ReliefRender(ramp.cview(), mrd::ConstView<PxF>{}, out.view(), fg);
        CHECK_NEAR(out.at(10, 10).red, 0.4f + (1.f - 0.4f) * 0.5f, 1e-5);
        CHECK_NEAR(out.at(0, 10).red, 0.2f, 1e-5);
    }
    // Depth blur: everything in focus is an exact copy; a depth ramp keeps
    // the focused column sharp and softens the far side.
    {
        ImageF stripes(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) stripes.at(x, y) = PxF{1.f, (x & 1) ? 1.f : 0.f, 0.5f, 0.5f};
        mrd::ReliefArgs zb;
        zb.mode = mrd::kReliefDepthBlur;
        zb.has_bumps = 1;
        zb.zmax = 4.f;
        zb.bd = 6;
        zb.samples = 64;
        zb.zfocus = 0.5f;
        zb.zdof = 1.f;  // everything in focus
        mrd::ReliefRender(stripes.cview(), ramp.cview(), out.view(), zb);
        CHECK(out.at(9, 10).red == stripes.at(9, 10).red);
        zb.zfocus = 0.2f;  // ramp depth 0.2 + 0.02 x: x = 0 in focus, far side blurred
        zb.zdof = 0.02f;
        zb.zrange = 0.2f;
        mrd::ReliefRender(stripes.cview(), ramp.cview(), out.view(), zb);
        CHECK(out.at(0, 10).red == stripes.at(0, 10).red);
        CHECK(std::fabs(out.at(20, 10).red - 0.5f) < 0.3f);
    }
    // Denoise: zero amounts are a copy (the YCbCr round trip is exact);
    // full amounts on a flat field are a copy too. Beauty: a pixel far from
    // the skin color is untouched. Relight: zero lights + ambient 1 = copy;
    // a light overhead a flat surface gives ambient + 1 x falloff.
    {
        mrd::ReliefArgs dn;
        dn.mode = mrd::kReliefDenoise;
        dn.amt_l = dn.amt_c = 0.f;
        dn.r = 2;
        dn.wx = dn.wy = 2.f;
        dn.range = 0.1f;
        mrd::ReliefRender(ramp.cview(), mrd::ConstView<PxF>{}, out.view(), dn);
        CHECK_NEAR(out.at(9, 7).red, ramp.at(9, 7).red, 1e-5);
        dn.amt_l = dn.amt_c = 1.f;
        mrd::ReliefRender(flat.cview(), mrd::ConstView<PxF>{}, out.view(), dn);
        CHECK_NEAR(out.at(12, 10).blue, 0.2f, 1e-5);
        mrd::ReliefArgs bt;
        bt.mode = mrd::kReliefBeauty;
        bt.skin_cb = 0.3f;  // far from the flat test color
        bt.skin_cr = -0.3f;
        bt.lo[0] = 0.f;
        bt.hi[0] = 1.f;
        bt.amt_l = 1.f;
        bt.bright = 0.5f;
        mrd::ReliefRender(flat.cview(), mrd::ConstView<PxF>{}, out.view(), bt);
        CHECK_NEAR(out.at(12, 10).red, 0.6f, 1e-5);
        mrd::ReliefArgs rl;
        rl.mode = mrd::kReliefRelight;
        rl.ambient = 1.f;
        rl.lc[0][0] = rl.lc[0][1] = rl.lc[0][2] = 0.f;
        mrd::ReliefRender(flat.cview(), mrd::ConstView<PxF>{}, out.view(), rl);
        CHECK_NEAR(out.at(12, 10).red, 0.6f, 1e-6);
        rl.ambient = 0.2f;
        rl.lc[0][0] = rl.lc[0][1] = rl.lc[0][2] = 1.f;
        rl.lp[0][0] = 12.5f;
        rl.lp[0][1] = 10.5f;
        rl.lp[0][2] = 50.f;
        rl.lfall = 50.f;  // q = 1 -> falloff 1/2
        mrd::ReliefRender(flat.cview(), mrd::ConstView<PxF>{}, out.view(), rl);
        CHECK_NEAR(out.at(12, 10).red, 0.6f * (0.2f + 0.5f), 1e-5);
    }
    // Screens: white is paper, black is ink, mid-gray covers ~half.
    {
        const int SW = 48, SH = 40;
        ImageF white(SW, SH), black(SW, SH), gray(SW, SH), red(SW, SH), sout(SW, SH);
        for (int i = 0; i < SW * SH; ++i) {
            white.px[i] = PxF{1.f, 1.f, 1.f, 1.f};
            black.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
            gray.px[i] = PxF{1.f, 0.5f, 0.5f, 0.5f};
            red.px[i] = PxF{1.f, 1.f, 0.f, 0.f};
        }
        mrd::ReliefArgs h;
        h.mode = mrd::kReliefHalftone;
        h.cell = 8.f;
        h.bd = 8;
        const float th = 0.5f;
        h.cs[0] = std::cos(th);
        h.sn[0] = std::sin(th);
        auto srun = [&](const ImageF& src) { mrd::ReliefRender(src.cview(), mrd::ConstView<PxF>{}, sout.view(), h); };
        auto mean = [&](int ch) {
            double s = 0.0;
            for (int y = 8; y < SH - 8; ++y)
                for (int x = 8; x < SW - 8; ++x) {
                    const PxF& q = sout.at(x, y);
                    s += ch == 0 ? q.red : (ch == 1 ? q.green : q.blue);
                }
            return s / ((SW - 16) * (SH - 16));
        };
        srun(white);
        CHECK(sout.at(20, 20).red == 1.f && sout.at(7, 31).green == 1.f);
        srun(black);
        CHECK(sout.at(20, 20).red == 0.f && sout.at(7, 31).green == 0.f);
        srun(gray);
        CHECK_NEAR(mean(0), 0.5, 0.04);
        // Rings: same tone rules.
        h.mode = mrd::kReliefRings;
        h.ring_x = 3.f;
        h.ring_y = 5.f;
        h.bd = 1;
        srun(white);
        CHECK(sout.at(20, 20).red == 1.f);
        srun(gray);
        CHECK_NEAR(mean(0), 0.5, 0.04);
        // Color CMY: pure red prints magenta + yellow fully -> red on white paper.
        h.mode = mrd::kReliefHalftoneColor;
        h.bd = 8;
        h.screens = 3;
        for (int k = 0; k < 4; ++k) {
            h.cs[k] = std::cos(0.3f * k);
            h.sn[k] = std::sin(0.3f * k);
        }
        srun(red);
        CHECK_NEAR(sout.at(20, 20).red, 1.f, 1e-6);
        CHECK_NEAR(sout.at(20, 20).green, 0.f, 1e-6);
        CHECK_NEAR(sout.at(20, 20).blue, 0.f, 1e-6);
        // CMYK on black prints the key screen only, fully; RGB dots on white fill.
        h.screens = 4;
        srun(black);
        CHECK(sout.at(20, 20).green == 0.f);
        h.screens = -3;
        srun(white);
        CHECK(sout.at(20, 20).red == 1.f && sout.at(20, 20).blue == 1.f);
    }
    // Line screens, outlines, cartoon posterize, bilateral smoothing.
    {
        const int LW = 48, LH = 40;
        ImageF white(LW, LH), black(LW, LH), gray(LW, LH), step(LW, LH), lout(LW, LH);
        for (int y = 0; y < LH; ++y)
            for (int x = 0; x < LW; ++x) {
                white.at(x, y) = PxF{1.f, 1.f, 1.f, 1.f};
                black.at(x, y) = PxF{1.f, 0.f, 0.f, 0.f};
                gray.at(x, y) = PxF{1.f, 0.5f, 0.5f, 0.5f};
                const float v = x < LW / 2 ? 0.2f : 0.8f;
                step.at(x, y) = PxF{1.f, v, v, v};
            }
        mrd::ReliefArgs l;
        l.mode = mrd::kReliefLines;
        l.cell = 6.f;
        l.screens = 1;
        l.cs[0] = std::cos(0.7f);
        l.sn[0] = std::sin(0.7f);
        l.lw = 1.f;
        l.gx = l.gy = 0.5f;
        auto lrun = [&](const ImageF& src) { mrd::ReliefRender(src.cview(), mrd::ConstView<PxF>{}, lout.view(), l); };
        auto lmean = [&]() {
            double s = 0.0;
            for (int y = 6; y < LH - 6; ++y)
                for (int x = 6; x < LW - 6; ++x) s += lout.at(x, y).red;
            return s / ((LW - 12) * (LH - 12));
        };
        lrun(white);
        CHECK(lout.at(20, 20).red == 1.f && lout.at(9, 30).red == 1.f);
        lrun(black);
        CHECK(lout.at(20, 20).red == 0.f && lout.at(9, 30).red == 0.f);
        lrun(gray);
        CHECK_NEAR(lmean(), 0.5, 0.03);
        // Jittered strokes keep the tone.
        l.stroke_len = 9.f;
        l.jitter = 0.3f;
        l.salt = 77u;
        lrun(gray);
        CHECK_NEAR(lmean(), 0.5, 0.05);
        // A tone range: below lo nothing, above hi the full width.
        l.lo[0] = 0.6f;
        l.hi[0] = 0.8f;
        lrun(gray);
        CHECK(lout.at(20, 20).red == 1.f);
        // Outlines: none on a flat field, ink along a step.
        l.lw = 0.f;
        l.edge_gain = 10.f;
        l.edge_thr = 0.3f;
        l.edge_soft = 0.4f;
        lrun(gray);
        CHECK(lout.at(20, 20).red == 1.f);
        lrun(step);
        CHECK(lout.at(LW / 2, 20).red < 0.5f && lout.at(8, 20).red == 1.f);
        // Cartoon: posterize 0.6 into 5 levels -> 0.5; flat areas keep no outline.
        mrd::ReliefArgs ct;
        ct.mode = mrd::kReliefCartoon;
        ct.levels = 5;
        ct.poster_soft = 0.1f;
        ct.gx = ct.gy = 0.5f;
        ct.edge_gain = 10.f;
        ImageF six(LW, LH);
        for (int i = 0; i < LW * LH; ++i) six.px[i] = PxF{1.f, 0.6f, 0.6f, 0.6f};
        mrd::ReliefRender(six.cview(), mrd::ConstView<PxF>{}, lout.view(), ct);
        CHECK_NEAR(lout.at(20, 20).green, 0.5f, 1e-6);
        // Bilateral smoothing keeps a step that a plain gaussian blurs.
        ct.levels = 0;
        ct.edge_gain = 0.f;
        ct.r = 6;
        ct.wx = ct.wy = 4.f;
        mrd::ReliefRender(step.cview(), mrd::ConstView<PxF>{}, lout.view(), ct);
        const float plain = lout.at(LW / 2 - 1, 20).red;
        ct.range = 0.05f;
        mrd::ReliefRender(step.cview(), mrd::ConstView<PxF>{}, lout.view(), ct);
        const float bil = lout.at(LW / 2 - 1, 20).red;
        CHECK(plain > 0.3f);
        CHECK_NEAR(bil, 0.2f, 0.01);
    }
}

void TestPixelSort() {
    // One 64-pixel row of hashed grays; sort everything (threshold [0, 1]).
    const int W = 64;
    ImageF row(W, 1);
    for (int x = 0; x < W; ++x) {
        const float v = mrd::Hash01((uint32_t)x, 5u, 77u);
        row.at(x, 0) = PxF{1.f, v, v, v};
    }
    mrd::GatherArgs a;
    a.op = mrd::kGatherPixelSort;
    a.i[3] = 16;
    a.p[0] = 0.f;
    a.p[1] = 1.f;
    std::vector<float> in(W), out(W);
    int descIn = 0, descOut = 0;
    for (int x = 0; x < W; ++x) {
        in[x] = row.at(x, 0).red;
        out[x] = mrd::GatherPixel(row.cview(), a, x, 0).r;
        if (x > 0 && in[x] < in[x - 1]) ++descIn;
        if (x > 0 && out[x] < out[x - 1]) ++descOut;
    }
    // A permutation of the row (pixels are moved, never blended) ...
    std::vector<float> si = in, so = out;
    std::sort(si.begin(), si.end());
    std::sort(so.begin(), so.end());
    bool same = true;
    for (int x = 0; x < W; ++x) same = same && si[x] == so[x];
    CHECK(same);
    // ... ascending within each 16-pixel chunk: at most one descent per chunk boundary.
    CHECK(descOut <= W / 16 + 1);
    CHECK(descIn > descOut);
    // Nothing passes an empty threshold window: an exact copy.
    a.p[0] = 2.f;
    a.p[1] = 3.f;
    CHECK(mrd::GatherPixel(row.cview(), a, 9, 0).r == in[9]);
}

void TestStoneAndFields() {
    // Stone tiles on a flat field with no grout / bevel / variation / texture:
    // every stone carries the flat color; Mix 0 is an exact copy.
    ImageF flat(24, 24);
    for (auto& px : flat.px) px = PxF{1.f, 0.3f, 0.5f, 0.7f};
    mrd::GatherArgs s;
    s.op = mrd::kGatherStoneTile;
    s.p[0] = 6.f;
    s.p[1] = 1.f;
    s.p[11] = 0.25f;
    s.p[12] = 0.7f;
    CHECK(mrd::GatherPixel(flat.cview(), s, 11, 13).g == 0.5f);
    s.p[13] = 1.f;
    CHECK_NEAR(mrd::GatherPixel(flat.cview(), s, 11, 13).g, 0.5f, 1e-6);
    CHECK_NEAR(mrd::GatherPixel(flat.cview(), s, 3, 20).b, 0.7f, 1e-6);
    // With grout, some pixel between stones takes the grout color.
    s.p[2] = 3.f;
    s.p[3] = s.p[4] = s.p[5] = 0.f;
    float minG = 1.f;
    for (int y = 4; y < 20; ++y)
        for (int x = 4; x < 20; ++x) minG = std::min(minG, mrd::GatherPixel(flat.cview(), s, x, y).g);
    CHECK(minG < 0.1f);

    // Field remove on a combed image (even rows 0.2, odd rows 0.8), keeping
    // the upper field: odd rows are rebuilt from their neighbours, even rows
    // stay; the matte marks the rebuilt rows; a flat image is untouched.
    ImageF comb(10, 10);
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 10; ++x) {
            const float v = (y & 1) ? 0.8f : 0.2f;
            comb.at(x, y) = PxF{1.f, v, v, v};
        }
    mrd::GatherArgs f;
    f.op = mrd::kGatherDeinterlace;
    f.p[0] = 0.01f;
    CHECK_NEAR(mrd::GatherPixel(comb.cview(), f, 4, 5).r, 0.2f, 1e-6);
    CHECK(mrd::GatherPixel(comb.cview(), f, 4, 4).r == 0.2f);
    f.i[1] = 1;  // blend: (0.2 + 2 x 0.8 + 0.2) / 4
    CHECK_NEAR(mrd::GatherPixel(comb.cview(), f, 4, 5).r, 0.5f, 1e-6);
    f.i[2] = 1;
    CHECK(mrd::GatherPixel(comb.cview(), f, 4, 5).r == 1.f);
    CHECK(mrd::GatherPixel(comb.cview(), f, 4, 4).r == 0.f);
    f.i[2] = 0;
    CHECK(mrd::GatherPixel(flat.cview(), f, 4, 5).g == 0.5f);
}

void TestConvolve() {
    // A single white pixel on opaque black.
    ImageF a(9, 9), out(9, 9);
    for (auto& px : a.px) px = PxF{1.f, 0.f, 0.f, 0.f};
    a.at(4, 4) = PxF{1.f, 1.f, 1.f, 1.f};
    mrd::ConvolveArgs c;
    // r = 0: a copy (to the premultiply round trip).
    mrd::ConvolveRender(a.cview(), mrd::ConstView<PxF>{}, out.view(), c);
    CHECK_NEAR(out.at(4, 4).red, 1.f, 1e-6);
    // Disc r = 2 (13 cells): the white pixel spreads as 1/13 over the disc.
    c.r = 2;
    mrd::ConvolveRender(a.cview(), mrd::ConstView<PxF>{}, out.view(), c);
    CHECK_NEAR(out.at(5, 4).green, 1.f / 13.f, 1e-6);
    CHECK_NEAR(out.at(6, 5).green, 0.f, 1e-6);
    CHECK_NEAR(out.at(4, 4).alpha, 1.f, 1e-6);
    // A 3x3 kernel image lit only right of center shifts the image right by 1.
    ImageF k(3, 3);
    for (auto& px : k.px) px = PxF{1.f, 0.f, 0.f, 0.f};
    k.at(2, 1) = PxF{1.f, 1.f, 1.f, 1.f};
    c.r = 1;
    mrd::ConvolveRender(a.cview(), k.cview(), out.view(), c);
    CHECK_NEAR(out.at(5, 4).blue, 1.f, 1e-6);
    CHECK_NEAR(out.at(4, 4).blue, 0.f, 1e-6);
    // Mix 0 is an exact copy.
    c.mix = 0.f;
    mrd::ConvolveRender(a.cview(), k.cview(), out.view(), c);
    CHECK(out.at(4, 4).red == 1.f && out.at(5, 4).red == 0.f);

    // Pixel mosh: no corruption is a copy; full corruption with a pure flow of
    // (2, 0) render px pulls every block's picture from 2 px to the left.
    ImageF ramp(16, 8);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 16; ++x) ramp.at(x, y) = PxF{1.f, (float)x / 16.f, 0.5f, 0.25f};
    mrd::GatherArgs m;
    m.op = mrd::kGatherPixelMosh;
    m.p[0] = 4.f;
    m.p[7] = 50.f;
    m.p[11] = 1.f;
    CHECK(mrd::GatherPixel(ramp.cview(), m, 7, 3).r == ramp.at(7, 3).red);
    m.p[1] = 1.f;
    m.p[4] = 2.f;
    CHECK_NEAR(mrd::GatherPixel(ramp.cview(), m, 7, 3).r, ramp.at(5, 3).red, 1e-6);
    CHECK_NEAR(mrd::GatherPixel(ramp.cview(), m, 12, 6).r, ramp.at(10, 6).red, 1e-6);
}

void TestTimeOps() {
    // Current frame: flat 0.5 grey (row 1 transparent); frame 1: flat 0.8.
    ImageF cur(4, 2), f1(4, 2), out(4, 2);
    for (int x = 0; x < 4; ++x) {
        cur.at(x, 0) = PxF{1.f, 0.5f, 0.5f, 0.5f};
        cur.at(x, 1) = PxF{0.f, 0.f, 0.f, 0.f};
        f1.at(x, 0) = PxF{1.f, 0.8f, 0.8f, 0.8f};
        f1.at(x, 1) = PxF{1.f, 0.8f, 0.8f, 0.8f};
    }
    mrd::ConstView<PxF> fr[1] = {f1.cview()};
    mrd::TimeArgs a;
    a.n = 1;
    a.lh = 2.f;
    // Hold: the frame only.
    a.op = mrd::kToSum;
    a.cur_w = 0.f;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(2, 0).red, 0.8f, 1e-6);
    // Average of the two.
    a.cur_w = 1.f;
    a.norm = 0.5f;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(2, 0).green, 0.65f, 1e-6);
    // Screen: 0.5 + 0.8 - 0.4.
    a.op = mrd::kToScreen;
    a.norm = 1.f;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(1, 0).blue, 0.9f, 1e-6);
    // Behind: the echo shows only where the current frame is empty.
    a.op = mrd::kToBehind;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(1, 0).red, 0.5f, 1e-6);
    CHECK_NEAR(out.at(1, 1).red, 0.8f, 1e-6);
    CHECK_NEAR(out.at(1, 1).alpha, 1.f, 1e-6);
    // Diff: |0.8 - 0.5| luma is motion; a zero-weight frame is none.
    a.op = mrd::kToDiff;
    a.thr = 0.1f;
    a.soft = 0.05f;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(0, 0).red, 1.f, 1e-6);
    a.f[0].w[0] = 0.f;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(0, 0).red, 0.f, 1e-6);
    // Mix 0: the current frame, exactly.
    a.mix = 0.f;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    CHECK(out.at(3, 0).red == 0.5f);
    // Row selector: s = 4 x ly / lh -> row 0 (ly 0.5) selects frame 1 (sel 1).
    mrd::TimeArgs s;
    s.n = 1;
    s.lh = 2.f;
    s.op = mrd::kToSum;
    s.sel_mode = 2;
    s.sel_scale = 4.f;
    s.f[0].sel = 1.f;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), s);
    CHECK_NEAR(out.at(0, 0).red, 0.8f, 1e-6);
    // Bilateral: a frame within tolerance averages in; one far off (moving
    // detail) is nearly ignored; the current alpha is kept.
    mrd::TimeArgs b;
    b.n = 1;
    b.lh = 2.f;
    b.op = mrd::kToBilateral;
    b.thr = 1.f;  // sigma far above 0.3: weight exp(-0.09) ~ 0.914
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), b);
    const float wb = std::exp(-0.09f);
    CHECK_NEAR(out.at(0, 0).red, (0.5f + wb * 0.8f) / (1.f + wb), 1e-5);
    CHECK_NEAR(out.at(0, 0).alpha, 1.f, 1e-6);
    b.thr = 0.05f;  // 0.3 is six sigmas: the current frame survives
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), b);
    CHECK_NEAR(out.at(0, 0).red, 0.5f, 1e-6);
    CHECK(out.at(1, 1).alpha == 0.f);  // the current (transparent) alpha is kept
    // Identical frames change nothing.
    mrd::ConstView<PxF> same[1] = {cur.cview()};
    b.thr = 0.1f;
    mrd::TimeRender(cur.cview(), same, mrd::ConstView<PxF>{}, out.view(), b);
    CHECK_NEAR(out.at(2, 0).green, 0.5f, 1e-6);
}

void TestFlow() {
    // A textured frame (smooth detail + hashed speckle) and the same scene shifted by (sx, sy):
    // frame1(p + v) = frame0(p), the field's v = (sx, sy) wherever the scene has texture.
    const int W = 192, H = 144;
    auto scene = [](float x, float y) {
        // Natural-looking texture: multi-scale value noise (no repetition: a sum of sines is periodic, so
        // a block match is genuinely ambiguous on it), plus fine speckle.
        return 0.15f + 0.4f * mrd::ValueNoise01(x, y, 28.f, 11u) + 0.25f * mrd::ValueNoise01(x, y, 13.f, 22u) +
               0.14f * mrd::ValueNoise01(x, y, 6.f, 33u) + 0.06f * mrd::Hash01((uint32_t)(int32_t)std::floor(x + 512.f), (uint32_t)(int32_t)std::floor(y + 512.f), 44u);
    };
    auto render = [&](ImageF& im, int sx, int sy) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float v = scene((float)(x - sx), (float)(y - sy));
                im.at(x, y) = PxF{1.f, v, v, v};
            }
    };
    ImageF f0(W, H), f1(W, H), field(W, H);
    render(f0, 0, 0);
    mrd::FlowArgs a;
    a.block = 16;
    a.cr = 6;
    a.lw = (float)W;
    a.lh = (float)H;
    for (int k = 0; k < 2; ++k) {
        a.wx0[k] = 0.f;
        a.wy0[k] = 0.f;
    }
    struct Shift {
        int sx, sy;
    };
    // Small (inside the fine refinement), large (needs the coarse level: 4 px steps, then +-3), and none.
    for (const Shift s : {Shift{3, -2}, Shift{17, 9}, Shift{-22, 5}, Shift{0, 0}}) {
        render(f1, s.sx, s.sy);
        mrd::FlowEstimate(f0.cview(), f1.cview(), a, field.view());
        float worst = 0.f;
        // Interior only: near the frame edge a shifted block's true match lies outside the frame.
        const int mx = std::abs(s.sx) + 40, my = std::abs(s.sy) + 40;  // + the median's and the interpolation's reach
        for (int y = my; y < H - my; ++y)
            for (int x = mx; x < W - mx; ++x)
                worst = std::max(worst, std::max(std::fabs(field.at(x, y).red - (float)s.sx),
                                                 std::fabs(field.at(x, y).green - (float)s.sy)));
        CHECK(worst < 0.01f);
    }
    // A flat frame has no information: a zero field, never a spurious huge vector.
    ImageF flat(W, H);
    for (int i = 0; i < W * H; ++i) flat.px[i] = PxF{1.f, 0.5f, 0.5f, 0.5f};
    mrd::FlowEstimate(flat.cview(), flat.cview(), a, field.view());
    bool zero = true;
    for (int i = 0; i < W * H; ++i) zero = zero && field.px[i].red == 0.f && field.px[i].green == 0.f;
    CHECK(zero);
    // The interpolation: two block columns with vectors 2 and 6 meet halfway between their centers.
    const int sx2[2] = {2, 6}, sy2[2] = {0, 0};
    float vx, vy;
    mrd::FlowField(sx2, sy2, 2, 1, 16, 8.f, 8.f, &vx, &vy);  // the left block's center
    CHECK_NEAR(vx, 2.f, 1e-6);
    mrd::FlowField(sx2, sy2, 2, 1, 16, 16.f, 8.f, &vx, &vy);  // 1/2 of the way across
    CHECK_NEAR(vx, 4.f, 1e-6);
    mrd::FlowField(sx2, sy2, 2, 1, 16, 2.f, 8.f, &vx, &vy);  // before the first center: held
    CHECK_NEAR(vx, 2.f, 1e-6);
    // The median smoothing drops a lone outlier block and keeps a consistent neighborhood.
    int px[9] = {4, 4, 4, 4, 40, 4, 4, 4, 4}, py[9] = {1, 1, 1, 1, -30, 1, 1, 1, 1}, ok[9] = {1, 1, 1, 1, 1, 1, 1, 1, 1};
    int mx, my;
    mrd::FlowSmoothBlock(px, py, ok, 3, 3, 1, 1, &mx, &my);
    CHECK(mx == 4 && my == 1);
    ok[0] = ok[1] = ok[2] = ok[3] = ok[5] = ok[6] = ok[7] = ok[8] = 0;  // only the outlier is valid
    mrd::FlowSmoothBlock(px, py, ok, 3, 3, 1, 1, &mx, &my);
    CHECK(mx == 40 && my == -30);
    ok[4] = 0;  // none valid: 0
    mrd::FlowSmoothBlock(px, py, ok, 3, 3, 1, 1, &mx, &my);
    CHECK(mx == 0 && my == 0);
    // An unmeasurable block takes the median of the measurable ones within 3 blocks: a row of five
    // blocks, vectors 6 | - | - | - | 8: the middle one reaches both (upper median 8); one 4 away reaches none.
    const int rx[5] = {6, 99, 99, 99, 8}, ry[5] = {0, 0, 0, 0, 0}, rv[5] = {1, 0, 0, 0, 1};
    mrd::FlowSmoothBlock(rx, ry, rv, 5, 1, 2, 0, &mx, &my);
    CHECK(mx == 8 && my == 0);
    const int rv2[5] = {1, 0, 0, 0, 0};
    mrd::FlowSmoothBlock(rx, ry, rv2, 5, 1, 4, 0, &mx, &my);
    CHECK(mx == 0);  // block 4 is 4 blocks from block 0: out of reach
    mrd::FlowSmoothBlock(rx, ry, rv2, 5, 1, 3, 0, &mx, &my);
    CHECK(mx == 6);  // 3 blocks away: reached
    // The aperture problem: a bright disc on a smooth vertical gradient, moving (2, 1). The gradient's
    // blocks only fix the vertical motion (their x would be a guess); only the disc's edge blocks are
    // measurable, and their vector fills the sky around the disc (within 3 blocks), in x as well.
    ImageF g0(W, H), g1(W, H);
    auto disc = [&](ImageF& im, int sx, int sy) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float dx = (float)(x - sx) - 96.f, dy = (float)(y - sy) - 72.f;
                const float v = dx * dx + dy * dy < 24.f * 24.f ? 0.95f : 0.2f + 0.5f * (float)(y - sy) / (float)H;
                im.at(x, y) = PxF{1.f, v, v, v};
            }
    };
    disc(g0, 0, 0);
    disc(g1, 2, 1);
    mrd::FlowEstimate(g0.cview(), g1.cview(), a, field.view());
    float worst = 0.f;
    for (int y = 48; y < 96; y += 4)
        for (int x = 72; x < 120; x += 4)
            worst = std::max(worst, std::max(std::fabs(field.at(x, y).red - 2.f), std::fabs(field.at(x, y).green - 1.f)));
    CHECK(worst < 0.01f);
}

void TestFeedbackDistortions() {
    // Frame: an x ramp (red = x / 63); the map: luma 0.01 x. One affine-identity echo, nothing else.
    const int W = 64, H = 48;
    ImageF cur(W, H), f1(W, H), map(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            cur.at(x, y) = PxF{1.f, 0.f, 0.f, 0.f};
            f1.at(x, y) = PxF{1.f, (float)x / 63.f, 0.f, 0.f};
            const float m = 0.01f * (float)x;
            map.at(x, y) = PxF{1.f, m, m, m};
        }
    mrd::ConstView<PxF> fr[1] = {f1.cview()};
    mrd::TimeArgs a;
    a.n = 1;
    a.lh = (float)H;
    a.op = mrd::kToSum;
    a.cur_w = 0.f;
    a.f[0].affine = 1;  // identity
    // No distortion: the echo is the frame.
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(40, 20).red, 40.f / 63.f, 1e-6);
    // Bubble about (32.5, 24.5), radius 20: s = c + d (1 - b u^2), u = 1 - |d|^2 / R^2.
    a.f[0].bub = 0.5f;
    a.f[0].bub_n = 1;
    a.f[0].bub_cx = 32.5f;
    a.f[0].bub_cy = 24.5f;
    a.f[0].bub_r = 20.f;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    float dx = 40.5f - 32.5f;  // pixel (40, 24): lx = 40.5, ly = 24.5
    float u = 1.f - dx * dx / 400.f;
    float sx = 32.5f + dx * (1.f - 0.5f * u * u);
    CHECK_NEAR(out.at(40, 24).red, (sx - 0.5f) / 63.f, 1e-5);
    CHECK(out.at(40, 24).red < 40.f / 63.f);  // the center swells: it samples nearer the center
    // Outside the radius: untouched. At the center: untouched (d = 0).
    CHECK_NEAR(out.at(58, 24).red, 58.f / 63.f, 1e-6);
    CHECK_NEAR(out.at(32, 24).red, 32.f / 63.f, 1e-6);
    // Repeated twice (an older echo): the formula applied twice.
    a.f[0].bub_n = 2;
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a);
    float d2 = sx - 32.5f;
    float u2 = 1.f - d2 * d2 / 400.f;
    const float sx2 = 32.5f + d2 * (1.f - 0.5f * u2 * u2);
    CHECK_NEAR(out.at(40, 24).red, (sx2 - 0.5f) / 63.f, 1e-5);
    CHECK(sx2 < sx);
    // Lens: s += lens x grad(map luma) = lens x 0.01 in x (interior pixels): lens 100 shifts one pixel.
    a.f[0].bub = 0.f;
    a.f[0].bub_n = 0;
    a.f[0].lens = 100.f;
    a.lens_on = 1;
    mrd::TimeRender(cur.cview(), fr, map.cview(), out.view(), a);
    CHECK_NEAR(out.at(20, 10).red, 21.f / 63.f, 1e-5);
    CHECK_NEAR(out.at(20, 10).green, 0.f, 1e-6);
    a.f[0].lens = -200.f;
    mrd::TimeRender(cur.cview(), fr, map.cview(), out.view(), a);
    CHECK_NEAR(out.at(30, 10).red, 28.f / 63.f, 1e-5);
    // lens_on 0 ignores the map (and its lens value).
    a.lens_on = 0;
    mrd::TimeRender(cur.cview(), fr, map.cview(), out.view(), a);
    CHECK_NEAR(out.at(20, 10).red, 20.f / 63.f, 1e-6);
    // lens_on 2: the displacement is lens x the flow plane's vector (red = vx, green = vy), per pixel,
    // not the map's gradient. Frame: red = x / 63, green = y / 47; flow (2.5, 1) left of x 32, (0, 0) right.
    ImageF flow(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            f1.at(x, y) = PxF{1.f, (float)x / 63.f, (float)y / 47.f, 0.f};
            flow.at(x, y) = x < 32 ? PxF{1.f, 2.5f, 1.f, 0.f} : PxF{1.f, 0.f, 0.f, 0.f};
        }
    const mrd::ConstView<PxF> fl = flow.cview();
    a.lens_on = 2;
    a.f[0].lens = -1.f;  // the tap at p - v
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a, &fl);
    CHECK_NEAR(out.at(20, 10).red, (20.5f - 2.5f - 0.5f) / 63.f, 1e-5);
    CHECK_NEAR(out.at(20, 10).green, (10.5f - 1.f - 0.5f) / 47.f, 1e-5);
    CHECK_NEAR(out.at(40, 10).red, 40.f / 63.f, 1e-6);  // the right half: no motion, the frame itself
    a.f[0].lens = 0.5f;  // the tap at p + v / 2
    mrd::TimeRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), a, &fl);
    CHECK_NEAR(out.at(20, 10).red, (20.5f + 1.25f - 0.5f) / 63.f, 1e-5);
    CHECK_NEAR(out.at(20, 10).green, (10.5f + 0.5f - 0.5f) / 47.f, 1e-5);
}

void TestTimeGain() {
    // Current: 0.5 grey; reference layer: 0.25 grey (0.2 / 0.25 / 0.3 for color).
    ImageF cur(16, 8), ref(16, 8), refc(16, 8), out(16, 8);
    for (auto& px : cur.px) px = PxF{1.f, 0.5f, 0.5f, 0.5f};
    for (auto& px : ref.px) px = PxF{1.f, 0.25f, 0.25f, 0.25f};
    for (auto& px : refc.px) px = PxF{1.f, 0.2f, 0.25f, 0.3f};
    const mrd::ConstView<PxF>* kNoFrames = nullptr;
    mrd::TimeGainArgs a;
    a.gx = 2;
    a.gy = 1;
    a.lw = 16.f;
    a.lh = 8.f;
    a.ref_map = 1;
    a.gmin = 0.25f;
    a.gmax = 4.f;
    mrd::TimeGainRender(cur.cview(), kNoFrames, ref.cview(), out.view(), a);
    CHECK_NEAR(out.at(5, 3).red, 0.25f, 1e-6);
    CHECK_NEAR(out.at(5, 3).alpha, 1.f, 1e-6);
    // The correction is clamped to [gmin, gmax] and scaled by strength.
    a.gmin = 0.8f;
    mrd::TimeGainRender(cur.cview(), kNoFrames, ref.cview(), out.view(), a);
    CHECK_NEAR(out.at(5, 3).red, 0.4f, 1e-6);
    a.gmin = 0.25f;
    a.strength = 0.f;
    mrd::TimeGainRender(cur.cview(), kNoFrames, ref.cview(), out.view(), a);
    CHECK(out.at(5, 3).red == 0.5f);
    // Per channel: each channel follows the reference's.
    a.strength = 1.f;
    a.per_channel = 1;
    mrd::TimeGainRender(cur.cview(), kNoFrames, refc.cview(), out.view(), a);
    CHECK_NEAR(out.at(9, 2).red, 0.2f, 1e-6);
    CHECK_NEAR(out.at(9, 2).blue, 0.3f, 1e-6);
    // Frames reference: the average of the current (0.5) and one frame (0.25).
    mrd::TimeGainArgs f = a;
    f.ref_map = 0;
    f.per_channel = 0;
    f.n = 1;
    f.cur_w = 1.f;
    f.norm = 0.5f;
    mrd::ConstView<PxF> fr[1] = {ref.cview()};
    mrd::TimeGainRender(cur.cview(), fr, mrd::ConstView<PxF>{}, out.view(), f);
    CHECK_NEAR(out.at(3, 3).green, 0.375f, 1e-6);
    // Matte: only its area is measured. One cell; current: left half 0.5,
    // right 0.8; the frame: left 0.25 (flickered), right 0.8 (steady).
    ImageF cur2(16, 8), fr2(16, 8), mat(16, 8);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 16; ++x) {
            const bool left = x < 8;
            const float c = left ? 0.5f : 0.8f, g = left ? 0.25f : 0.8f, w = left ? 1.f : 0.f;
            cur2.at(x, y) = PxF{1.f, c, c, c};
            fr2.at(x, y) = PxF{1.f, g, g, g};
            mat.at(x, y) = PxF{1.f, w, w, w};
        }
    mrd::TimeGainArgs m = f;
    m.gx = 1;
    mrd::ConstView<PxF> fr2v[1] = {fr2.cview()};
    // No matte: gain = mean((C + F) / 2) / mean(C) = 0.5875 / 0.65 everywhere.
    mrd::TimeGainRender(cur2.cview(), fr2v, mrd::ConstView<PxF>{}, out.view(), m);
    CHECK_NEAR(out.at(2, 3).red, 0.5f * 0.5875f / 0.65f, 1e-5);
    // Matte (luma) on the left half: gain = 0.375 / 0.5, applied everywhere.
    m.matte_mode = 1;
    mrd::TimeGainRender(cur2.cview(), fr2v, mrd::ConstView<PxF>{}, out.view(), m, mat.cview());
    CHECK_NEAR(out.at(2, 3).red, 0.375f, 1e-5);
    CHECK_NEAR(out.at(12, 3).red, 0.8f * 0.75f, 1e-5);
    // Its alpha (opaque everywhere) restricts nothing.
    m.matte_mode = 2;
    mrd::TimeGainRender(cur2.cview(), fr2v, mrd::ConstView<PxF>{}, out.view(), m, mat.cview());
    CHECK_NEAR(out.at(2, 3).red, 0.5f * 0.5875f / 0.65f, 1e-5);
    // Matte on the steady right half: nothing to correct.
    for (auto& px : mat.px) px = PxF{1.f, 1.f - px.red, 1.f - px.green, 1.f - px.blue};
    m.matte_mode = 1;
    mrd::TimeGainRender(cur2.cview(), fr2v, mrd::ConstView<PxF>{}, out.view(), m, mat.cview());
    CHECK_NEAR(out.at(2, 3).red, 0.5f, 1e-5);
    // A matte that misses the layer entirely leaves it alone (gain 1).
    for (auto& px : mat.px) px = PxF{0.f, 0.f, 0.f, 0.f};
    mrd::TimeGainRender(cur2.cview(), fr2v, mrd::ConstView<PxF>{}, out.view(), m, mat.cview());
    CHECK_NEAR(out.at(2, 3).red, 0.5f, 1e-6);
    // A moving matte: the current frame through its matte (left half, 0.5), the
    // frame through its own (right half, 0.8): reference (0.25 + 0.4) / 2 over
    // alpha (0.5 + 0.5) / 2 = 0.65 against 0.5 -> gain 1.3.
    ImageF matL(16, 8), matR(16, 8);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 16; ++x) {
            const float l = x < 8 ? 1.f : 0.f;
            matL.at(x, y) = PxF{1.f, l, l, l};
            matR.at(x, y) = PxF{1.f, 1.f - l, 1.f - l, 1.f - l};
        }
    m.matte_mode = 1;
    m.frame_mattes = 1;
    mrd::ConstView<PxF> fmv[1] = {matR.cview()};
    mrd::TimeGainRender(cur2.cview(), fr2v, mrd::ConstView<PxF>{}, out.view(), m, matL.cview(), fmv);
    CHECK_NEAR(out.at(2, 3).red, 0.65f, 1e-5);
    // No matte at that frame's time: the frame drops out (reference = the current).
    mrd::ConstView<PxF> none[1] = {mrd::ConstView<PxF>{}};
    mrd::TimeGainRender(cur2.cview(), fr2v, mrd::ConstView<PxF>{}, out.view(), m, matL.cview(), none);
    CHECK_NEAR(out.at(2, 3).red, 0.5f, 1e-5);
}

void TestShuffleIndex() {
    // A permutation of [0, n) for sizes around the Feistel domain's powers of two.
    for (uint32_t n : {1u, 2u, 3u, 5u, 16u, 17u, 100u, 1000u, 4097u}) {
        for (uint32_t seed : {0u, 12345u}) {
            std::vector<int> seen(n, 0);
            bool in_range = true;
            for (uint32_t x = 0; x < n; ++x) {
                const uint32_t y = mrd::ShuffleIndex(x, n, seed);
                if (y >= n) {
                    in_range = false;
                    break;
                }
                seen[y]++;
            }
            CHECK(in_range);
            bool bijective = in_range;
            for (uint32_t i = 0; in_range && i < n; ++i) bijective = bijective && seen[i] == 1;
            CHECK(bijective);
        }
    }
    // Seeds give different orders; the same seed repeats.
    int moved = 0;
    for (uint32_t x = 0; x < 100; ++x) moved += mrd::ShuffleIndex(x, 100, 1) != mrd::ShuffleIndex(x, 100, 2);
    CHECK(moved > 50);
    CHECK(mrd::ShuffleIndex(7, 100, 3) == mrd::ShuffleIndex(7, 100, 3));
}

void TestLight3D() {
    // A 4x2 grey (0.5) surface; no ambient; one white light.
    ImageF src(4, 2), nrm(4, 2), out(4, 2);
    for (auto& px : src.px) px = PxF{1.f, 0.5f, 0.5f, 0.5f};
    mrd::Light3DArgs a;
    a.amb[0] = a.amb[1] = a.amb[2] = 0.f;
    a.lc[0][0] = a.lc[0][1] = a.lc[0][2] = 1.f;
    // Flat (no normal map), the light straight above pixel (1, 0): n.l = 1.
    a.lp[0][0] = 1.5f;
    a.lp[0][1] = 0.5f;
    a.lp[0][2] = 10.f;
    mrd::Light3DRender(src.cview(), mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(1, 0).red, 0.5f, 1e-6);
    CHECK_NEAR(out.at(1, 0).alpha, 1.f, 1e-6);
    // Pixel (1, 1) is one px off-axis: n.l = 10 / sqrt(101).
    CHECK_NEAR(out.at(1, 1).green, 0.5f * 10.f / std::sqrt(101.f), 1e-5);
    // A light 45 degrees up to the right of pixel (0, 0): n.l = cos 45.
    a.lp[0][0] = 10.5f;
    a.lp[0][1] = 0.5f;
    a.lp[0][2] = 10.f;
    mrd::Light3DRender(src.cview(), mrd::ConstView<PxF>{}, out.view(), a);
    CHECK_NEAR(out.at(0, 0).blue, 0.5f * 0.70710678f, 1e-5);
    // Normal map: (1, 0.5, 0.5) encodes +x (facing right, toward that light):
    // n.l = 10 / sqrt(200); (0, 0.5, 0.5) faces away: unlit.
    for (auto& px : nrm.px) px = PxF{1.f, 1.f, 0.5f, 0.5f};
    nrm.at(1, 0) = PxF{1.f, 0.f, 0.5f, 0.5f};
    mrd::Light3DRender(src.cview(), nrm.cview(), out.view(), a);
    CHECK_NEAR(out.at(0, 0).red, 0.5f * 10.f / std::sqrt(200.f), 1e-5);
    CHECK_NEAR(out.at(1, 0).red, 0.f, 1e-6);
    // Ambient only lights the unlit side; specular needs n.l > 0.
    a.amb[0] = a.amb[1] = a.amb[2] = 0.2f;
    a.ks = 1.f;
    mrd::Light3DRender(src.cview(), nrm.cview(), out.view(), a);
    CHECK_NEAR(out.at(1, 0).red, 0.1f, 1e-6);
    // Y up (OpenGL): green 1 is up the image — toward a light above the pixel row.
    a.ks = 0.f;
    a.amb[0] = a.amb[1] = a.amb[2] = 0.f;
    for (auto& px : nrm.px) px = PxF{1.f, 0.5f, 1.f, 0.5f};
    a.lp[0][0] = 0.5f;
    a.lp[0][1] = -9.5f;  // 10 px above pixel (0, 0), in the image plane
    a.lp[0][2] = 0.001f;
    a.y_up = 1;
    mrd::Light3DRender(src.cview(), nrm.cview(), out.view(), a);
    CHECK(out.at(0, 0).red > 0.49f);
    a.y_up = 0;  // DirectX: the same map faces down, away from it
    mrd::Light3DRender(src.cview(), nrm.cview(), out.view(), a);
    CHECK_NEAR(out.at(0, 0).red, 0.f, 1e-6);
}

void TestMotion() {
    // 8x6 A (red ramp, opaque) and B (flat blue, opaque).
    const int W = 8, H = 6;
    ImageF A(W, H), B(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            A.at(x, y) = PxF{1.f, (float)x / 8.f + 0.1f, 0.2f, 0.3f};
            B.at(x, y) = PxF{1.f, 0.f, 0.1f, 0.9f};
        }
    mrd::MotionArgs a;
    a.lw = (float)W;
    a.lh = (float)H;
    auto ident = [](float* m) {
        for (int i = 0; i < 9; ++i) m[i] = (i == 0 || i == 4 || i == 8) ? 1.f : 0.f;
    };
    for (int s = 0; s < 2; ++s)
        for (int k = 0; k < mrd::kMotionKeys; ++k) ident(a.key[s][k]);
    // Copies are bit-exact.
    a.comp = mrd::kMoCopyA;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), a);
    CHECK(out.at(3, 2).red == A.at(3, 2).red && out.at(3, 2).alpha == 1.f);
    a.comp = mrd::kMoCopyB;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), a);
    CHECK(out.at(3, 2).blue == B.at(3, 2).blue);
    // Identity cards dissolved at mix 0 = A (to rounding), at 0.5 = the average.
    a.comp = mrd::kMoDissolve;
    a.mix = 0.f;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), a);
    CHECK_NEAR(out.at(5, 3).red, A.at(5, 3).red, 1e-6);
    CHECK_NEAR(out.at(0, 0).alpha, 1.f, 1e-6);  // edge pixel fully covered
    a.mix = 0.5f;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), a);
    CHECK_NEAR(out.at(5, 3).blue, 0.5f * (0.3f + 0.9f), 1e-6);
    // A card shifted right by 2 px over B: the left two columns show B, the
    // rest A shifted (inverse map sx = lx - 2).
    for (int k = 0; k < mrd::kMotionKeys; ++k) a.key[0][k][2] = -2.f;
    a.comp = mrd::kMoCardA;
    a.statics = 2;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), a);
    CHECK_NEAR(out.at(0, 2).blue, 0.9f, 1e-6);
    CHECK_NEAR(out.at(1, 2).blue, 0.9f, 1e-6);
    CHECK_NEAR(out.at(4, 2).red, A.at(2, 2).red, 1e-6);
    // Half-pixel shift: the boundary pixel is half card, half B.
    for (int k = 0; k < mrd::kMotionKeys; ++k) a.key[0][k][2] = -0.5f;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), a);
    CHECK_NEAR(out.at(0, 2).blue, 0.5f * 0.3f + 0.5f * 0.9f, 1e-5);
    // A card behind the camera (w < 0) covers nothing.
    for (int k = 0; k < mrd::kMotionKeys; ++k) a.key[0][k][8] = -1.f;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), a);
    CHECK_NEAR(out.at(4, 2).blue, 0.9f, 1e-6);
    // Strips: nothing moves at u = 0, everything is gone at u = 1 (B shows),
    // and alternate strips slide opposite ways.
    mrd::MotionArgs s = a;
    s.mode = mrd::kMoStrips;
    s.comp = mrd::kMoCardA;
    s.samples = 1;
    s.p[0] = 1.f;  // slide along +x; strips stacked in y
    s.p[1] = 0.f;
    s.p[2] = 2.f;  // strip width
    s.p[3] = 4.f;
    s.p[4] = 3.f;
    s.p[6] = 0.f;
    s.p[7] = 0.5f;
    s.p[8] = 10.f;
    s.p[9] = -2.f;
    s.p[10] = 2.f;
    s.i[0] = 1;
    s.i[1] = 2;
    s.ease = 1;
    s.p[5] = 0.f;
    CHECK_NEAR(mrd::MotionStripOffset(3.5f, 0.5f, 0.f, s), 0.f, 1e-6);
    CHECK_NEAR(std::fabs(mrd::MotionStripOffset(3.5f, 0.5f, 1.f, s)), 10.f, 1e-5);
    CHECK(mrd::MotionStripOffset(3.5f, 2.5f, 1.f, s) * mrd::MotionStripOffset(3.5f, 4.5f, 1.f, s) < 0.f);
    mrd::MotionRender(A.cview(), B.cview(), out.view(), s);
    CHECK_NEAR(out.at(6, 1).red, A.at(6, 1).red, 1e-6);
    s.p[5] = 1.f;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), s);
    CHECK_NEAR(out.at(6, 1).blue, 0.9f, 1e-6);
    // Sequential order: the first strip (top) leads the last (bottom) mid-way.
    CHECK(std::fabs(mrd::MotionStripOffset(3.5f, 0.5f, 0.5f, s)) > std::fabs(mrd::MotionStripOffset(3.5f, 5.5f, 0.5f, s)));
    // Parallax (transition variant): progress 0 is A, 1 is B (strips cover
    // the frame, shift / bend eased away); the single variant at full amount
    // stays opaque.
    mrd::MotionArgs px = a;
    px.mode = mrd::kMoParallax;
    px.comp = mrd::kMoCardA;
    px.p[0] = 0.f;
    px.p[1] = 1.f;
    px.p[2] = 4.f;
    px.p[3] = 4.f;
    px.p[4] = 3.f;
    px.p[6] = 0.f;
    px.p[7] = 2.f;
    px.p[8] = 0.3f;
    px.p[9] = 1.f;
    px.p[10] = 1.f;
    px.p[11] = 0.5f;
    px.p[12] = 0.f;
    px.i[0] = 1;
    px.p[5] = 0.f;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), px);
    CHECK_NEAR(out.at(5, 3).red, A.at(5, 3).red, 1e-6);
    px.p[5] = 1.f;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), px);
    CHECK_NEAR(out.at(5, 3).blue, 0.9f, 1e-5);
    CHECK_NEAR(out.at(0, 0).blue, 0.9f, 1e-5);
    px.i[0] = 0;
    mrd::MotionRender(A.cview(), B.cview(), out.view(), px);
    CHECK_NEAR(out.at(4, 3).alpha, 1.f, 1e-5);
}

void TestBlend() {
    const F4 base{0.5f, 0.4f, 0.2f, 1.f}, top{0.2f, 0.8f, 0.6f, 1.f};
    mrd::BlendArgs a;
    a.kind = 1;
    a.swap = 0;  // B (top) over A (base)
    // Normal, opaque top: the top; half-transparent top: an even mix.
    F4 o = mrd::BlendPixel(base, top, a);
    CHECK_NEAR(o.r, 0.2f, 1e-6);
    CHECK_NEAR(o.a, 1.f, 1e-6);
    F4 half = top;
    half.a = 0.5f;
    o = mrd::BlendPixel(base, half, a);
    CHECK_NEAR(o.g, 0.6f, 1e-6);
    // Multiply / screen on opaque inputs.
    a.mode = mrd::kBlMultiply;
    o = mrd::BlendPixel(base, top, a);
    CHECK_NEAR(o.g, 0.32f, 1e-6);
    a.mode = mrd::kBlScreen;
    o = mrd::BlendPixel(base, top, a);
    CHECK_NEAR(o.b, 0.2f + 0.6f - 0.12f, 1e-6);
    // Top over a transparent base keeps the top color and alpha.
    a.mode = mrd::kBlMultiply;
    o = mrd::BlendPixel(F4{}, half, a);
    CHECK_NEAR(o.r, 0.2f, 1e-6);
    CHECK_NEAR(o.a, 0.5f, 1e-6);
    // Luminosity: the result takes the top's luma (0.3/0.59/0.11 weights).
    a.mode = mrd::kBlLuminosity;
    o = mrd::BlendPixel(base, top, a);
    CHECK_NEAR(0.3f * o.r + 0.59f * o.g + 0.11f * o.b, 0.3f * 0.2f + 0.59f * 0.8f + 0.11f * 0.6f, 1e-5);
    // Swap puts A on top.
    a.mode = mrd::kBlNormal;
    a.swap = 1;
    o = mrd::BlendPixel(base, top, a);
    CHECK_NEAR(o.r, 0.5f, 1e-6);
    // Math: add a constant 0.25 to the color; alpha kept; Amount 0 = copy.
    mrd::BlendArgs m;
    m.kind = 2;
    m.mode = mrd::kBlAdd;
    m.use_const = 1;
    m.k[0] = m.k[1] = m.k[2] = 0.25f;
    const F4 semi{0.5f, 0.4f, 0.2f, 0.6f};
    o = mrd::BlendPixel(semi, F4{}, m);
    CHECK_NEAR(o.r, 0.75f, 1e-6);
    CHECK_NEAR(o.a, 0.6f, 1e-6);
    m.opacity = 0.f;
    o = mrd::BlendPixel(semi, F4{}, m);
    CHECK(o.r == 0.5f && o.b == 0.2f);
    // Identity adjustments change nothing; saturation 0 gives gray.
    a.swap = 0;
    a.adjust = 1;
    o = mrd::BlendPixel(base, top, a);
    CHECK_NEAR(o.g, 0.8f, 1e-6);
    a.sat[1] = 0.f;
    o = mrd::BlendPixel(base, top, a);
    CHECK_NEAR(o.r, o.b, 1e-6);
}

void TestStabilize() {
    // A textured layer and frames holding it moved by known shifts (content
    // at x in the current frame sits at x + s in the frame; clamped edges).
    const int W = 80, H = 60;
    ImageF cur(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = 0.5f + 0.3f * std::sin(0.37f * x + 0.11f * y) * std::cos(0.29f * y - 0.05f * x) +
                            0.15f * (float)((x * 7 + y * 13) % 5) / 4.f;
            cur.at(x, y) = PxF{1.f, v, 0.8f * v, 1.f - 0.5f * v};
        }
    auto shifted = [&](int sx, int sy) {
        ImageF f(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                f.at(x, y) = cur.at(std::min(std::max(x - sx, 0), W - 1), std::min(std::max(y - sy, 0), H - 1));
        return f;
    };
    const ImageF f1 = shifted(3, -2), f2 = shifted(-5, 4);
    mrd::StabArgs a;
    a.n = 2;
    a.w[0] = a.w[1] = 1.f;
    a.r = 8;
    a.lw = W;
    a.lh = H;
    CHECK(mrd::StabRadius(a) == 8);
    CHECK(mrd::StabSad(cur.cview(), f1.cview(), a, 8, 0, 0, 0, 0, 3, -2, 0, a.gx, 0, a.gy) == 0);
    CHECK(mrd::StabSad(cur.cview(), f1.cview(), a, 8, 0, 0, 0, 0, 2, -2, 0, a.gx, 0, a.gy) > 0);
    // The integer minimum, and an exact match refines to exactly 0.
    std::vector<float> sad(17 * 17);
    for (int j = 0; j < 17; ++j)
        for (int i = 0; i < 17; ++i)
            sad[(size_t)j * 17 + i] =
                (float)mrd::StabSad(cur.cview(), f2.cview(), a, 8, 0, 0, 0, 0, i - 8, j - 8, 0, a.gx, 0, a.gy);
    int bi = 0, bj = 0;
    mrd::StabPick(sad.data(), 8, &bi, &bj);
    CHECK(bi - 8 == -5 && bj - 8 == 4);
    float rx = 1.f, ry = 1.f;
    float tx = 0.f;
    mrd::StabRefine(cur.cview(), f2.cview(), a, 8, 0, 0, 0, 0, -5, 4, 0, a.gx, 0, a.gy, 1, &rx, &ry, &tx);
    CHECK(rx == 0.f && ry == 0.f);
    // Ties go to the first in scan order.
    const float tie[9] = {5.f, 1.f, 5.f, 5.f, 5.f, 1.f, 5.f, 5.f, 5.f};
    mrd::StabPick(tie, 1, &bi, &bj);
    CHECK(bi == 1 && bj == 0);
    // A sub-pixel shift (bilinear, 0.4 px right): the step lands near it.
    ImageF fs(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            fs.at(x, y) = mrd::Traits<PxF>::store(mrd::WarpSample(cur.cview(), (float)x + 0.5f - 0.4f, (float)y + 0.5f,
                                                                  mrd::WarpEdge::Hold));
    mrd::StabRefine(cur.cview(), fs.cview(), a, 8, 0, 0, 0, 0, 0, 0, 0, a.gx, 0, a.gy, 1, &rx, &ry, &tx);
    CHECK(std::fabs(rx - 0.4f) < 0.1f && std::fabs(ry) < 0.1f);
    // The path: m = (3 - 5, -2 + 4) / 3; out(x) = C(x - m).
    const mrd::ConstView<PxF> fr[2] = {f1.cview(), f2.cview()};
    mrd::StabRender(cur.cview(), fr, out.view(), a);
    const float mx = -2.f / 3.f, my = 2.f / 3.f;
    const F4 e = mrd::WarpSample(cur.cview(), 40.5f - mx, 30.5f - my, mrd::WarpEdge::Transparent);
    CHECK_NEAR(out.at(40, 30).green, e.g, 1e-6);
    {
        ImageF out2(W, H);
        mrd::StabArgs b2 = a;
        b2.motion = 2;
        mrd::StabRender(cur.cview(), fr, out2.view(), b2);
        bool same2 = true;
        for (int i = 0; i < W * H; ++i) same2 = same2 && out2.px[i].green == out.px[i].green;
        CHECK(same2);
    }
    float cmx = 0.f, cmy = 0.f;
    const float ddx[2] = {3.f, -5.f}, ddy[2] = {-2.f, 4.f};
    mrd::StabPath(ddx, ddy, a, &cmx, &cmy);
    CHECK_NEAR(cmx, mx, 1e-6);
    CHECK_NEAR(cmy, my, 1e-6);
    // Max Correction clamps the length; a weight-0 frame is ignored.
    mrd::StabArgs b = a;
    b.max_corr = 0.5f;
    mrd::StabPath(ddx, ddy, b, &cmx, &cmy);
    CHECK_NEAR(std::sqrt(cmx * cmx + cmy * cmy), 0.5f, 1e-6);
    b = a;
    b.w[1] = 0.f;
    mrd::StabPath(ddx, ddy, b, &cmx, &cmy);
    CHECK_NEAR(cmx, 1.5f, 1e-6);
    CHECK_NEAR(cmy, -1.f, 1e-6);
    // Correction 0: an exact copy; a ROI-shifted window matches the full render.
    b = a;
    b.amount = 0.f;
    mrd::StabRender(cur.cview(), fr, out.view(), b);
    bool same = true;
    for (int i = 0; i < W * H; ++i) same = same && out.px[i].green == cur.px[i].green;
    CHECK(same);
    ImageF part(30, 20), full(W, H);
    mrd::StabRender(cur.cview(), fr, full.view(), a);
    b = a;
    b.layer_x0 = 25.f;
    b.layer_y0 = 17.f;
    b.origin_x = 25;
    b.origin_y = 17;
    b.f_origin_x[0] = b.f_origin_x[1] = 25;
    b.f_origin_y[0] = b.f_origin_y[1] = 17;
    mrd::StabRender(cur.cview(), fr, part.view(), b);
    same = true;
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 30; ++x) same = same && part.at(x, y).green == full.at(x + 25, y + 17).green;
    CHECK(same);
}

void TestStabilizeTurn() {
    // Stabilization v2: a frame holding the texture turned 1.5 degrees, scaled
    // 1.02 and shifted (1, -2) about the layer center (content at p in the
    // current frame sits at c + s R (p - c) + t there). With the current frame
    // weightless, the path is that frame's motion: the output should reproduce
    // the frame; translation alone cannot.
    const int W = 96, H = 72;
    ImageF cur(W, H), fr(W, H), out(W, H);
    auto tex = [](float x, float y) {
        return 0.5f + 0.25f * std::sin(0.41f * x + 0.13f * y) * std::cos(0.31f * y - 0.07f * x) +
               0.2f * std::sin(0.9f * x - 0.6f * y) * std::sin(0.23f * x + 0.8f * y);
    };
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = tex(x + 0.5f, y + 0.5f);
            cur.at(x, y) = PxF{1.f, v, v, v};
        }
    const float th = 1.5f * 3.14159265f / 180.f, s = 1.02f, tx0 = 1.f, ty0 = -2.f;
    const float cx = W * 0.5f, cy = H * 0.5f, ca = std::cos(th) / s, sa = std::sin(th) / s;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float ux = x + 0.5f - cx - tx0, uy = y + 0.5f - cy - ty0;
            const float px = cx + ca * ux + sa * uy, py = cy - sa * ux + ca * uy;  // (s R)^-1
            const float v = tex(px, py);
            fr.at(x, y) = PxF{1.f, v, v, v};
        }
    mrd::StabArgs a;
    a.n = 1;
    a.w[0] = 1.f;
    a.cur_w = 0.f;
    a.r = 8;
    a.lw = W;
    a.lh = H;
    a.edge = 4;
    const mrd::ConstView<PxF> frs[1] = {fr.cview()};
    auto err = [&](const ImageF& o) {
        float e = 0.f;
        for (int y = 16; y < H - 16; ++y)
            for (int x = 16; x < W - 16; ++x) e = std::max(e, std::fabs(o.at(x, y).red - fr.at(x, y).red));
        return e;
    };
    a.motion = 1;
    mrd::StabRender(cur.cview(), frs, out.view(), a);
    const float e1 = err(out);
    a.motion = 2;
    mrd::StabRender(cur.cview(), frs, out.view(), a);
    const float e2 = err(out);
    CHECK(e2 < 0.075f);
    CHECK(e2 < 0.3f * e1);
    // Quarter geometry: the quarters partition the grid; centers are symmetric.
    int i0, i1, j0, j1;
    mrd::StabQuarter(a, 3, &i0, &i1, &j0, &j1);
    CHECK(i0 == a.gx / 2 && i1 == a.gx && j0 == a.gy / 2 && j1 == a.gy);
    float X[4], Y[4];
    for (int q = 0; q < 4; ++q) mrd::StabQuarterCenter(a, 8, q, &X[q], &Y[q]);
    CHECK(X[0] < 0.f && X[1] > 0.f && Y[0] < 0.f && Y[2] > 0.f);
    CHECK_NEAR(X[0] + X[1], 0.f, 1.01);
    CHECK_NEAR(Y[0] + Y[2], 0.f, 1.01);
    // The fit: exact quarter displacements of a known turn.
    float dx[4], dy[4], ta = 0.f, tb = 0.f;
    const float one[4] = {1.f, 1.f, 1.f, 1.f};
    const float QX[4] = {-24.f, 24.f, -24.f, 24.f}, QY[4] = {-18.f, -18.f, 18.f, 18.f};
    const float L = 60.f, aa = 0.01f, bb = -0.02f;
    auto quarters = [&](float fa, float fb) {
        for (int q = 0; q < 4; ++q) {
            dx[q] = 2.f + fa * QX[q] - fb * QY[q];
            dy[q] = -1.f + fb * QX[q] + fa * QY[q];
        }
    };
    quarters(aa, bb);
    mrd::StabFitTurn(dx, dy, one, QX, QY, L, 2.f, -1.f, &ta, &tb);
    CHECK_NEAR(ta, aa, 1e-5);
    CHECK_NEAR(tb, bb, 1e-5);
    // Only two textured quarters: no turn.
    const float two[4] = {1.f, 1.f, 0.f, 0.f};
    mrd::StabFitTurn(dx, dy, two, QX, QY, L, 2.f, -1.f, &ta, &tb);
    CHECK(ta == 0.f && tb == 0.f);
    // A turn within matching noise (0.07 px at the quarters): none.
    quarters(0.002f, 0.f);
    mrd::StabFitTurn(dx, dy, one, QX, QY, L, 2.f, -1.f, &ta, &tb);
    CHECK(ta == 0.f && tb == 0.f);
    // One quarter far off (something moving there): none.
    quarters(aa, bb);
    dx[3] += 5.f;
    mrd::StabFitTurn(dx, dy, one, QX, QY, L, 2.f, -1.f, &ta, &tb);
    CHECK(ta == 0.f && tb == 0.f);
    // No lever arm (quarter centers near the middle): none.
    quarters(aa, bb);
    mrd::StabFitTurn(dx, dy, one, QX, QY, 400.f, 2.f, -1.f, &ta, &tb);
    CHECK(ta == 0.f && tb == 0.f);
    // The path's turn averages the frames' (weight-0 frames skipped) x amount.
    mrd::StabArgs p;
    p.n = 3;
    p.w[0] = 1.f;
    p.w[1] = 0.f;
    p.w[2] = 1.f;
    p.cur_w = 1.f;
    p.amount = 0.5f;
    const float fta[3] = {0.03f, 9.f, 0.f}, ftb[3] = {-0.01f, 9.f, 0.04f};
    float A = 0.f, B = 0.f;
    mrd::StabPathTurn(fta, ftb, p, &A, &B);
    CHECK_NEAR(A, 0.5f * 0.03f / 3.f, 1e-7);
    CHECK_NEAR(B, 0.5f * 0.03f / 3.f, 1e-7);
}

// ---- Stabilize: the engine split (StabMeasure / StabPathFromMotions / StabApply) --------------------

// A non-periodic test texture (smooth value noise, three scales): a periodic one aliases the sparse SAD
// grid (the engine's honest limit) and would test the texture, not the engine.
float StabNoiseHash(int x, int y, int s) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFF) / 16777215.f;
}
float StabValueNoise(float x, float y, int s) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = (int)fx, iy = (int)fy;
    float u = x - fx, v = y - fy;
    u = u * u * (3.f - 2.f * u);
    v = v * v * (3.f - 2.f * v);
    const float a = StabNoiseHash(ix, iy, s), b = StabNoiseHash(ix + 1, iy, s), c = StabNoiseHash(ix, iy + 1, s),
                d = StabNoiseHash(ix + 1, iy + 1, s);
    const float top = a + (b - a) * u, bot = c + (d - c) * u;
    return top + (bot - top) * v;
}
float StabTexture(float x, float y) {
    return 0.15f + 0.45f * StabValueNoise(x / 3.7f, y / 3.7f, 1) + 0.3f * StabValueNoise(x / 9.3f, y / 9.3f, 2) +
           0.2f * StabValueNoise(x / 21.f, y / 21.f, 3);
}

template <class P>
struct StabImg {
    std::vector<P> px;
    int w, h;
    StabImg(int w_, int h_) : px((size_t)w_ * h_), w(w_), h(h_) {}
    mrd::ConstView<P> cview() const { return {px.data(), w, h, (std::ptrdiff_t)(w * sizeof(P))}; }
    mrd::View<P> view() { return {px.data(), w, h, (std::ptrdiff_t)(w * sizeof(P))}; }
};

// The texture as a frame whose content sits at c + s R (p - c) + t (a shaken camera), contrast scaled by
// `contrast` about the mid grey and `noise` (rms, in 0..1 units; deterministic per `seed`) added.
template <class P>
StabImg<P> StabShaken(int W, int H, float tx, float ty, float th, float s, float contrast = 1.f, float noise = 0.f,
                      uint32_t seed = 0) {
    StabImg<P> im(W, H);
    const float cx = W * 0.5f, cy = H * 0.5f, ca = std::cos(th) / s, sa = std::sin(th) / s;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float ux = x + 0.5f - cx - tx, uy = y + 0.5f - cy - ty;
            float v = 0.5f + (StabTexture(cx + ca * ux + sa * uy, cy - sa * ux + ca * uy) - 0.5f) * contrast;
            if (noise > 0.f) {  // a sum of 4 uniforms: close to Gaussian, sd = noise
                float g = 0.f;
                for (int k = 0; k < 4; ++k) g += StabNoiseHash(x, y, (int)(seed * 8u + (uint32_t)k + 11u)) - 0.5f;
                v += g * noise * 1.7320508f;  // sd of the sum of 4 U(-.5,.5) = sqrt(4/12) = 0.577: x sqrt(3)
            }
            im.px[(size_t)y * W + x] = mrd::Traits<P>::store(F4{v, v * 0.9f, 1.f - 0.5f * v, 1.f});
        }
    return im;
}

void TestStabilizeEngineSplit() {
    // The luma plane stands in for the pixels exactly: every code survives load -> StabQ.
    for (int q = 0; q < 256; ++q) CHECK(mrd::StabQ(mrd::Traits<mrd::PxQ>::load(mrd::PxQ{(uint8_t)q})) == q);
    CHECK(mrd::Traits<mrd::PxQ>::store(F4{0.5f, 0.5f, 0.5f, 1.f}).q == 128);

    const int W = 96, H = 72;
    const StabImg<PxF> cur = StabShaken<PxF>(W, H, 0, 0, 0, 1);
    const StabImg<PxF> f0 = StabShaken<PxF>(W, H, 3.f, -2.f, 0, 1), f1 = StabShaken<PxF>(W, H, -5.25f, 4.5f, 0, 1),
                       f2 = StabShaken<PxF>(W, H, 1.5f, 0.75f, 0.02f, 1.01f);
    const mrd::ConstView<PxF> fr[3] = {f0.cview(), f1.cview(), f2.cview()};
    mrd::StabArgs a;
    a.n = 3;
    a.w[0] = 1.f;
    a.w[1] = 0.75f;
    a.w[2] = 0.5f;
    a.r = 8;
    a.lw = W;
    a.lh = H;

    // The measurement finds the shifts the frames were made with.
    mrd::StabMotion m0 = mrd::StabMeasure(cur.cview(), f0.cview(), a, 0, 0, 0, 0);
    CHECK_NEAR(m0.dx, 3.f, 0.06);
    CHECK_NEAR(m0.dy, -2.f, 0.06);
    CHECK(m0.ta == 0.f && m0.tb == 0.f);  // motion 1: no turn
    mrd::StabMotion m1 = mrd::StabMeasure(cur.cview(), f1.cview(), a, 0, 0, 0, 0);
    CHECK_NEAR(m1.dx, -5.25f, 0.08);
    CHECK_NEAR(m1.dy, 4.5f, 0.08);

    // StabRender == StabMeasure per neighbor, then StabPathFromMotions, then StabApply: exactly, for every
    // pixel (the split moved statements, not arithmetic), v1 and v2.
    for (int motion = 1; motion <= 2; ++motion) {
        mrd::StabArgs b = a;
        b.motion = motion;
        b.zoom = 1.05f;
        b.edge = 4;
        StabImg<PxF> whole(W, H), pieces(W, H);
        mrd::StabRender(cur.cview(), fr, whole.view(), b);
        mrd::StabMotion mo[3];
        for (int k = 0; k < 3; ++k) mo[k] = mrd::StabMeasure(cur.cview(), fr[k], b, 0, 0, 0, 0);
        float mx, my, A, B;
        mrd::StabPathFromMotions(mo, b, &mx, &my, &A, &B);
        mrd::StabApply(cur.cview(), pieces.view(), b, mx, my, A, B);
        bool same = true;
        for (size_t i = 0; i < whole.px.size(); ++i)
            same = same && whole.px[i].red == pieces.px[i].red && whole.px[i].green == pieces.px[i].green &&
                   whole.px[i].blue == pieces.px[i].blue;
        CHECK(same);
        if (motion == 1) {
            CHECK(A == 0.f && B == 0.f);
            // the path is the weighted mean: (1 x 3 + .75 x -5.25 + .5 x 1.5) / 3.25
            CHECK_NEAR(mx, (3.f - 5.25f * 0.75f + 1.5f * 0.5f) / 3.25f, 0.06);
        } else {
            CHECK(std::fabs(A) + std::fabs(B) > 0.f);  // the turned frame moves the path's turn
        }
    }
    // A weight-0 frame is skipped unread: its motion may be anything.
    {
        mrd::StabArgs b = a;
        b.w[1] = 0.f;
        mrd::StabMotion mo[3] = {m0, mrd::StabMotion{999.f, -999.f, 9.f, 9.f}, m0};
        float mx, my, A, B;
        mrd::StabPathFromMotions(mo, b, &mx, &my, &A, &B);
        CHECK_NEAR(mx, (3.f * 1.f + 3.f * 0.5f) / 2.5f, 1e-4);
    }
    // An out-of-range neighbor count reads no further than the arrays hold (it used to run off them).
    {
        mrd::StabArgs b = a;
        b.n = 40;
        for (int k = 3; k < 16; ++k) b.w[k] = 0.f;
        mrd::StabMotion mo[40];
        mo[0] = m0;
        mo[1] = m1;
        mrd::StabMotion m2 = mrd::StabMeasure(cur.cview(), f2.cview(), a, 0, 0, 0, 0);
        mo[2] = m2;
        float mx40, my40, A40, B40, mx3, my3, A3, B3;
        mrd::StabPathFromMotions(mo, b, &mx40, &my40, &A40, &B40);
        b.n = 3;
        mrd::StabPathFromMotions(mo, b, &mx3, &my3, &A3, &B3);
        CHECK(mx40 == mx3 && my40 == my3 && A40 == A3 && B40 == B3);
        b.n = -5;  // nothing at all
        mrd::StabPathFromMotions(mo, b, &mx3, &my3, &A3, &B3);
        CHECK(mx3 == 0.f && my3 == 0.f);
        StabImg<PxF> o1(W, H), o2(W, H);
        b = a;
        b.n = 40;
        mrd::StabRender(cur.cview(), fr, o1.view(), b);
        mrd::StabRender(cur.cview(), fr, o2.view(), a);
        bool same = true;
        for (size_t i = 0; i < o1.px.size(); ++i) same = same && o1.px[i].green == o2.px[i].green;
        CHECK(same);
    }

    // The luma plane: StabQPlane writes StabQ of every pixel (the layer window of a view placed anywhere)
    // and the engine measures a plane exactly as it measures the pixels.
    for (int motion = 1; motion <= 2; ++motion) {
        mrd::StabArgs b = a;
        b.motion = motion;
        std::vector<uint8_t> qc((size_t)W * H), qf((size_t)W * H);
        mrd::StabQPlane(cur.cview(), W, H, 0, 0, qc.data(), W);
        mrd::StabQPlane(f2.cview(), W, H, 0, 0, qf.data(), W);
        bool planes = true;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) planes = planes && qc[(size_t)y * W + x] == mrd::StabQ(mrd::Traits<PxF>::load(cur.px[(size_t)y * W + x]));
        CHECK(planes);
        std::vector<mrd::PxQ> pc((size_t)W * H), pf((size_t)W * H);
        for (size_t i = 0; i < pc.size(); ++i) pc[i] = {qc[i]}, pf[i] = {qf[i]};
        const mrd::ConstView<mrd::PxQ> vc{pc.data(), W, H, W}, vf{pf.data(), W, H, W};
        const mrd::StabMotion p = mrd::StabMeasure(vc, vf, b, 0, 0, 0, 0);
        const mrd::StabMotion q = mrd::StabMeasure(cur.cview(), f2.cview(), b, 0, 0, 0, 0);
        CHECK(p.dx == q.dx && p.dy == q.dy && p.ta == q.ta && p.tb == q.tb);
    }
    {  // a window of the layer from a view that starts elsewhere; taps outside read 0
        std::vector<uint8_t> win(40 * 30);
        mrd::StabQPlane(cur.cview(), 40, 30, -10, -5, win.data(), 40);  // layer (0,0) = view (10, 5)
        CHECK(win[0] == (uint8_t)mrd::StabQ(mrd::Traits<PxF>::load(cur.px[(size_t)5 * W + 10])));
        std::vector<uint8_t> off(40 * 30, 7);
        mrd::StabQPlane(cur.cview(), 40, 30, 80, 60, off.data(), 40);  // layer (0,0) = view (-80,-60): all outside
        bool zero = true;
        for (uint8_t v : off) zero = zero && v == 0;
        CHECK(zero);
    }

    // Golden: the Live output of each depth / motion mode, as a sum over the picture, recorded with the
    // old StabRender before the split (the exact output of 13 configurations was compared bit for bit then);
    // a tolerance, not a hash, so a compiler that fuses a multiply-add differently still passes.
    auto sum_of = [&](auto tag, int motion, int subpixel, float zoom, int edge) {
        using P = decltype(tag);
        const StabImg<P> c8 = StabShaken<P>(W, H, 0, 0, 0, 1);
        const StabImg<P> g0 = StabShaken<P>(W, H, 3.f, -2.f, 0.02f, 1.01f), g1 = StabShaken<P>(W, H, -5.25f, 4.5f, -0.02f, 1.f / 1.01f);
        const mrd::ConstView<P> gf[2] = {g0.cview(), g1.cview()};
        mrd::StabArgs b = a;
        b.n = 2;
        b.motion = motion;
        b.subpixel = subpixel;
        b.zoom = zoom;
        b.edge = edge;
        StabImg<P> o(W, H);
        mrd::StabRender(c8.cview(), gf, o.view(), b);
        double sum = 0.0;
        for (const P& p : o.px) sum += (double)mrd::Traits<P>::load(p).g;
        return sum;
    };
    CHECK_NEAR(sum_of(mrd::Px8{}, 1, 1, 1.f, 1), 3719.266852, 1e-3);
    CHECK_NEAR(sum_of(mrd::Px8{}, 2, 1, 1.1f, 4), 3704.890382, 1e-3);
    CHECK_NEAR(sum_of(mrd::Px16{}, 1, 0, 1.f, 4), 3719.364380, 1e-3);
    CHECK_NEAR(sum_of(mrd::Px16{}, 2, 1, 1.f, 1), 3718.317261, 1e-3);
    CHECK_NEAR(sum_of(PxF{}, 1, 1, 1.05f, 4), 3707.066993, 1e-3);
    CHECK_NEAR(sum_of(PxF{}, 2, 1, 1.f, 4), 3718.314919, 1e-3);
}

// ---- Stabilize analysis: the banded solver, the path solve, the cache format, the signature, the analyzer -------

void TestStabBandSolver() {
    std::mt19937 rng(5);
    auto uni = [&](double lo, double hi) { return lo + (hi - lo) * (double)(rng() & 0xFFFFFF) / 16777215.0; };
    for (int trial = 0; trial < 30; ++trial) {
        const int n = 6 + (int)(rng() % 50), hb = 1 + (int)(rng() % 7);
        std::vector<double> A((size_t)n * n, 0.0), b((size_t)n);
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j <= std::min(n - 1, i + hb); ++j) A[(size_t)i * n + j] = A[(size_t)j * n + i] = uni(-1.0, 1.0);
        for (int i = 0; i < n; ++i) {
            double s = 0.0;
            for (int j = 0; j < n; ++j) s += std::fabs(A[(size_t)i * n + j]);
            A[(size_t)i * n + i] = s + 0.1 + uni(0.0, 1.0);  // diagonally dominant: positive definite
            b[(size_t)i] = uni(-5.0, 5.0);
        }
        // dense reference: Gaussian elimination without pivoting (SPD)
        std::vector<double> M = A, x = b;
        for (int k = 0; k < n; ++k)
            for (int i = k + 1; i < n; ++i) {
                const double f = M[(size_t)i * n + k] / M[(size_t)k * n + k];
                for (int j = k; j < n; ++j) M[(size_t)i * n + j] -= f * M[(size_t)k * n + j];
                x[(size_t)i] -= f * x[(size_t)k];
            }
        for (int i = n - 1; i >= 0; --i) {
            double s = x[(size_t)i];
            for (int j = i + 1; j < n; ++j) s -= M[(size_t)i * n + j] * x[(size_t)j];
            x[(size_t)i] = s / M[(size_t)i * n + i];
        }
        mrd::StabBandSolver S(n, hb);
        for (int i = 0; i < n; ++i)
            for (int j = i; j <= std::min(n - 1, i + hb); ++j) S.Add(i, j, A[(size_t)i * n + j]);
        if (n - 1 > hb) S.Add(0, n - 1, 123.0);  // outside the band: ignored
        std::vector<double> rhs = b;
        CHECK(S.Solve(&rhs));
        double worst = 0.0;
        for (int i = 0; i < n; ++i) worst = std::max(worst, std::fabs(rhs[(size_t)i] - x[(size_t)i]));
        CHECK(worst < 1e-9);
    }
    mrd::StabBandSolver bad(3, 1);  // not positive definite
    bad.Add(0, 0, 1.0);
    bad.Add(1, 1, -1.0);
    bad.Add(2, 2, 1.0);
    std::vector<double> r3 = {1.0, 1.0, 1.0};
    CHECK(!bad.Solve(&r3));
}

// Ground-truth poses: a random walk of translations (and turns / scales for motion 2).
struct StabTruth {
    std::vector<double> ex, ey, la, th;  // translation, log scale, turn
};
StabTruth StabMakeTruth(int n, int motion, unsigned seed) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> g(0.0, 1.0);
    StabTruth t;
    t.ex.assign((size_t)n, 0.0);
    t.ey = t.ex;
    t.la = t.ex;
    t.th = t.ex;
    for (int i = 1; i < n; ++i) {
        t.ex[(size_t)i] = 0.9 * t.ex[(size_t)i - 1] + 0.9 * g(rng);
        t.ey[(size_t)i] = 0.9 * t.ey[(size_t)i - 1] + 0.9 * g(rng);
        if (motion == 2) {
            t.la[(size_t)i] = 0.9 * t.la[(size_t)i - 1] + 0.004 * g(rng);
            t.th[(size_t)i] = 0.9 * t.th[(size_t)i - 1] + 0.006 * g(rng);
        }
    }
    return t;
}
// The pair (f, g) as the solver wants it: s_fg = s_g / s_f, e_fg = e_g - s_fg e_f.
mrd::StabPair StabMakePair(const StabTruth& t, int f, int g, double noise_px, std::mt19937* rng) {
    std::normal_distribution<double> gauss(0.0, 1.0);
    auto s_of = [&](int i, double* sr, double* si) {
        const double m = std::exp(t.la[(size_t)i]);
        *sr = m * std::cos(t.th[(size_t)i]);
        *si = m * std::sin(t.th[(size_t)i]);
    };
    double fr, fi, gr, gi;
    s_of(f, &fr, &fi);
    s_of(g, &gr, &gi);
    const double den = fr * fr + fi * fi;
    const double sr = (gr * fr + gi * fi) / den, si = (gi * fr - gr * fi) / den;
    mrd::StabPair p;
    p.f = f;
    p.g = g;
    p.dx = t.ex[(size_t)g] - (sr * t.ex[(size_t)f] - si * t.ey[(size_t)f]);
    p.dy = t.ey[(size_t)g] - (sr * t.ey[(size_t)f] + si * t.ex[(size_t)f]);
    p.ta = sr - 1.0;
    p.tb = si;
    if (noise_px > 0.0) {
        p.dx += noise_px * gauss(*rng);
        p.dy += noise_px * gauss(*rng);
    }
    const double w = noise_px > 0.0 ? 1.0 / (noise_px * noise_px) : 100.0;
    p.jxx = p.jyy = w;
    p.jxy = 0.0;
    p.wturn = w;
    return p;
}

void TestStabSolve() {
    const int N = 80;
    std::mt19937 rng(11);
    // Consistent pairs at strides 1..8: the poses come back exactly (translations; then turns and scales).
    for (int motion = 1; motion <= 2; ++motion) {
        const StabTruth t = StabMakeTruth(N, motion, 3u + (unsigned)motion);
        std::vector<mrd::StabPair> pairs;
        for (int g = 1; g < N; ++g)
            for (int s = 1; s <= 8 && g - s >= 0; ++s) pairs.push_back(StabMakePair(t, g - s, g, 0.0, &rng));
        std::vector<mrd::StabPose> poses;
        mrd::StabSolveStats st;
        mrd::StabSolvePath(N, pairs.data(), pairs.size(), motion, &poses, &st);
        CHECK((int)poses.size() == N);
        double worst = 0.0, worst_s = 0.0;
        for (int i = 0; i < N; ++i) {
            const mrd::StabPose& p = poses[(size_t)i];
            worst = std::max(worst, std::max(std::fabs(p.ex - t.ex[(size_t)i]), std::fabs(p.ey - t.ey[(size_t)i])));
            const double m = std::exp(t.la[(size_t)i]);
            worst_s = std::max(worst_s, std::max(std::fabs(p.a - (m * std::cos(t.th[(size_t)i]) - 1.0)),
                                                 std::fabs(p.b - m * std::sin(t.th[(size_t)i]))));
        }
        CHECK(worst < 1e-5);
        if (motion == 2) CHECK(worst_s < 1e-6);
        else CHECK(poses[5].a == 0.0 && poses[5].b == 0.0);  // translation-only: the identity similarity
        CHECK(st.rms_px < 1e-5 && st.downweighted == 0 && st.pairs == (int)pairs.size());
        CHECK(poses[0].ex == 0.0 && poses[0].ey == 0.0);  // frame 0 is the anchor
    }

    // Noisy pairs: the hop chain adds its errors up, measuring across strides does not.
    {
        const StabTruth t = StabMakeTruth(N, 1, 21);
        auto solve_err = [&](int max_stride) {
            std::mt19937 r(99);
            std::vector<mrd::StabPair> pairs;
            for (int g = 1; g < N; ++g)
                for (int s = 1; s <= max_stride && g - s >= 0; ++s) pairs.push_back(StabMakePair(t, g - s, g, 0.3, &r));
            std::vector<mrd::StabPose> poses;
            mrd::StabSolvePath(N, pairs.data(), pairs.size(), 1, &poses);
            // the error of the path as the stabilizer uses it: pose differences between frames a few apart
            double e2 = 0.0;
            int cnt = 0;
            for (int i = 4; i + 4 < N; ++i) {
                const double mx = 0.5 * (poses[(size_t)i - 4].ex + poses[(size_t)i + 4].ex) - poses[(size_t)i].ex;
                const double tx = 0.5 * (t.ex[(size_t)i - 4] + t.ex[(size_t)i + 4]) - t.ex[(size_t)i];
                e2 += (mx - tx) * (mx - tx);
                ++cnt;
            }
            double drift = 0.0;
            for (int i = 0; i < N; ++i) drift = std::max(drift, std::fabs(poses[(size_t)i].ex - t.ex[(size_t)i]));
            return std::make_pair(std::sqrt(e2 / cnt), drift);
        };
        const auto chain = solve_err(1), multi = solve_err(8);
        CHECK(multi.first < 0.5 * chain.first);
        CHECK(multi.second < 0.5 * chain.second);
        std::printf("  solve: chain path rms %.3f drift %.3f; strides 1..8 path rms %.3f drift %.3f\n", chain.first, chain.second, multi.first, multi.second);
    }

    // Outliers: a sixth of the pairs are garbage of the same stated information; the robust weights discount them.
    {
        const StabTruth t = StabMakeTruth(N, 1, 31);
        std::mt19937 r(5);
        std::vector<mrd::StabPair> pairs;
        for (int g = 1; g < N; ++g)
            for (int s = 1; s <= 8 && g - s >= 0; ++s) {
                mrd::StabPair p = StabMakePair(t, g - s, g, 0.1, &r);
                if (r() % 6 == 0) {
                    p.dx += (double)(int)(r() % 21) - 10.0;
                    p.dy += (double)(int)(r() % 21) - 10.0;
                }
                pairs.push_back(p);
            }
        std::vector<mrd::StabPose> poses;
        mrd::StabSolveStats st;
        mrd::StabSolvePath(N, pairs.data(), pairs.size(), 1, &poses, &st);
        double e2 = 0.0;
        for (int i = 0; i < N; ++i)
            e2 += std::pow(poses[(size_t)i].ex - t.ex[(size_t)i], 2) + std::pow(poses[(size_t)i].ey - t.ey[(size_t)i], 2);
        std::printf("  solve: outliers rms %.3f (down %d of %d)\n", std::sqrt(e2 / N), st.downweighted, st.pairs);
        CHECK(std::sqrt(e2 / N) < 0.2);
        CHECK(st.downweighted > 0);
    }

    // A frame nothing measures (all its pairs carry no information): it lies on the line between the frames that are, the
    // frames it separates stay connected through the others, and its precision says it is unpinned.
    {
        const StabTruth t = StabMakeTruth(N, 1, 41);
        std::mt19937 r(1);
        std::vector<mrd::StabPair> pairs;
        for (int g = 1; g < N; ++g)
            for (int s = 1; s <= 8 && g - s >= 0; ++s) {
                mrd::StabPair p = StabMakePair(t, g - s, g, 0.0, &r);
                if (g == 40 || g - s == 40) p.jxx = p.jyy = p.jxy = p.wturn = 0.0;  // frame 40 is black
                pairs.push_back(p);
            }
        std::vector<mrd::StabPose> poses;
        mrd::StabSolvePath(N, pairs.data(), pairs.size(), 1, &poses);
        // 39 and 41 are connected by stride 2: the path through 40 interpolates (weak prior of consecutive frames)
        CHECK_NEAR(poses[39].ex, t.ex[39], 1e-4);
        CHECK_NEAR(poses[41].ex, t.ex[41], 1e-4);
        CHECK_NEAR(poses[40].ex, 0.5 * (poses[39].ex + poses[41].ex), 1e-3);
        CHECK(poses[40].precision < 1e-9 && poses[39].precision > 100.0);
    }

    // Degenerate inputs never crash and never leave the identity unless there is something to solve.
    {
        std::vector<mrd::StabPose> poses;
        mrd::StabSolvePath(0, nullptr, 0, 1, &poses);
        CHECK(poses.empty());
        mrd::StabSolvePath(1, nullptr, 0, 1, &poses);
        CHECK(poses.size() == 1 && poses[0].ex == 0.0 && poses[0].a == 0.0);
        mrd::StabPair bad[4];
        bad[0].f = 3;
        bad[0].g = 3;  // f >= g
        bad[1].f = -1;
        bad[1].g = 2;
        bad[2].f = 0;
        bad[2].g = 99;  // out of range
        bad[3].f = 0;
        bad[3].g = 1;
        bad[3].dx = std::numeric_limits<double>::quiet_NaN();
        bad[3].jxx = bad[3].jyy = 1.0;
        mrd::StabSolvePath(5, bad, 4, 2, &poses);
        bool identity = poses.size() == 5;
        for (const auto& p : poses) identity = identity && p.ex == 0.0 && p.ey == 0.0 && p.a == 0.0 && p.b == 0.0;
        CHECK(identity);
    }
    // The information floor: eigenvalue-wise J / (1 + J f^2), orientation kept.
    {
        double xx, xy, yy;
        mrd::StabInfoFloor(1e6, 0.0, 0.0, 0.1, &xx, &xy, &yy);
        CHECK_NEAR(xx, 1e6 / 10001.0, 1e-6);  // a clean match tops out at 1 / sigma_floor^2 = 100
        CHECK(yy == 0.0 && xy == 0.0);
        mrd::StabInfoFloor(4.0, 0.0, 9.0, 0.1, &xx, &xy, &yy);
        CHECK_NEAR(xx, 4.0 / 1.04, 1e-9);
        CHECK_NEAR(yy, 9.0 / 1.09, 1e-9);
        mrd::StabInfoFloor(50.0, 50.0, 50.0, 0.1, &xx, &xy, &yy);  // rank 1 along (1, 1)
        CHECK_NEAR(xx, 25.0, 1e-9);  // eigenvalues 100 and 0 -> 100 / (1 + 100 x 0.01) = 50 along (1, 1) / sqrt 2
        CHECK_NEAR(yy, 25.0, 1e-9);
        CHECK_NEAR(xy, 25.0, 1e-9);
        mrd::StabInfoFloor(0.0, 0.0, 0.0, 0.1, &xx, &xy, &yy);
        CHECK(xx == 0.0 && xy == 0.0 && yy == 0.0);
    }
}

void TestStabCache() {
    // CRC-32 (IEEE) check value.
    const char* kat = "123456789";
    CHECK(mrd::StabCrc32(reinterpret_cast<const uint8_t*>(kat), 9) == 0xCBF43926u);

    // The key: every measurement-relevant input changes it; Subpixel is a boolean.
    mrd::StabCacheKeyIn k;
    k.search_range = 16;
    k.gx = 24;
    k.gy = 16;
    k.subpixel = 1;
    k.layer_w = 1920;
    k.layer_h = 1080;
    k.time_step = 1000;
    k.time_scale = 24000;
    const uint64_t k0 = mrd::StabCacheKey(k);
    CHECK(k0 == mrd::StabCacheKey(k));
    auto differs = [&](void (*mut)(mrd::StabCacheKeyIn&)) {
        mrd::StabCacheKeyIn t = k;
        mut(t);
        return mrd::StabCacheKey(t) != k0;
    };
    CHECK(differs([](mrd::StabCacheKeyIn& t) { t.search_range = 17; }));
    CHECK(differs([](mrd::StabCacheKeyIn& t) { t.gx = 12; }));
    CHECK(differs([](mrd::StabCacheKeyIn& t) { t.gy = 8; }));
    CHECK(differs([](mrd::StabCacheKeyIn& t) { t.subpixel = 0; }));
    CHECK(differs([](mrd::StabCacheKeyIn& t) { t.layer_w = 1919; }));
    CHECK(differs([](mrd::StabCacheKeyIn& t) { t.layer_h = 1081; }));
    CHECK(differs([](mrd::StabCacheKeyIn& t) { t.time_step = 1001; }));
    CHECK(differs([](mrd::StabCacheKeyIn& t) { t.time_scale = 30000; }));
    {
        mrd::StabCacheKeyIn t = k;
        t.subpixel = 7;
        CHECK(mrd::StabCacheKey(t) == k0);
    }

    // A cache of known poses (similarities about the layer centre) with signatures.
    std::mt19937 rng(7);
    auto uni = [&](double lo, double hi) { return lo + (hi - lo) * (double)(rng() & 0xFFFFFF) / 16777215.0; };
    const int N = 40;
    mrd::StabCache c;
    c.key = k0;
    c.first_frame = 12;
    c.time_step = 1000;
    c.time_scale = 24000;
    c.layer_w = 1920;
    c.layer_h = 1080;
    c.motion = 2;
    c.weak = 3;
    c.frames.resize((size_t)N);
    for (int i = 0; i < N; ++i) {
        mrd::StabCacheFrame& f = c.frames[(size_t)i];
        f.ex = (float)uni(-30, 30);
        f.ey = (float)uni(-30, 30);
        f.a = (float)uni(-0.03, 0.03);
        f.b = (float)uni(-0.03, 0.03);
        for (int b = 0; b < mrd::kStabSigBytes; ++b) f.sig[b] = (uint8_t)(rng() & 0xFF);
    }
    c.frames[0] = mrd::StabCacheFrame();  // the anchor: the identity

    // T(f -> g) o A_f == A_g (similarities about the centre: p -> s p + e with c = 0 here).
    auto stored_at = [&](const mrd::StabCacheFrame& f, double qx, double qy, double* ox, double* oy) {
        *ox = (1.0 + f.a) * qx - f.b * qy + f.ex;
        *oy = f.b * qx + (1.0 + f.a) * qy + f.ey;
    };
    double worst = 0.0;
    for (int f = 0; f < N; f += 5)
        for (int g = 1; g < N; g += 7) {
            mrd::StabMotion r;
            CHECK(mrd::StabCacheRelative(c.frames[(size_t)f], c.frames[(size_t)g], 1.f, &r));
            for (double qx : {-200.0, 120.0}) {
                double ax, ay, bx, by;
                stored_at(c.frames[(size_t)f], qx, 60.0, &ax, &ay);  // A_f(q)
                const double rx = (1.0 + r.ta) * ax - r.tb * ay + r.dx, ry = r.tb * ax + (1.0 + r.ta) * ay + r.dy;
                stored_at(c.frames[(size_t)g], qx, 60.0, &bx, &by);  // A_g(q)
                worst = std::max(worst, std::max(std::fabs(rx - bx), std::fabs(ry - by)));
            }
        }
    CHECK(worst < 5e-3);
    {  // ds scales the translation only; a degenerate scale refuses
        mrd::StabMotion r1, r2;
        CHECK(mrd::StabCacheRelative(c.frames[3], c.frames[9], 1.f, &r1));
        CHECK(mrd::StabCacheRelative(c.frames[3], c.frames[9], 0.5f, &r2));
        CHECK_NEAR(r2.dx, 0.5f * r1.dx, 1e-5);
        CHECK_NEAR(r2.ta, r1.ta, 1e-7);
        mrd::StabCacheFrame dead;
        dead.a = -1.f;  // s = 0
        mrd::StabMotion r3;
        CHECK(!mrd::StabCacheRelative(dead, c.frames[3], 1.f, &r3));
    }

    // Serialization: byte layout, round trip, determinism.
    std::vector<uint8_t> blob;
    mrd::StabCacheSerialize(c, &blob);
    CHECK(blob.size() == mrd::StabCacheBytes((size_t)N));
    CHECK(blob.size() == 64u + 24u * (size_t)N);
    CHECK(blob[0] == 'M' && blob[1] == 'S' && blob[2] == 'T' && blob[3] == 'A');
    CHECK(blob[4] == 1 && blob[5] == 0 && blob[6] == 64 && blob[7] == 0);  // version 1, header 64, little-endian
    CHECK(blob[48] == 24 && blob[49] == 0 && blob[20] == (uint8_t)N);
    mrd::StabCacheView v;
    CHECK(mrd::StabCacheOpen(blob.data(), blob.size(), true, &v) == mrd::StabCacheStatus::Ok);
    CHECK(v.key == k0 && v.first_frame == 12 && v.count == (uint32_t)N && v.motion == 2 && v.weak == 3);
    CHECK(v.time_step == 1000 && v.time_scale == 24000 && v.layer_w == 1920 && v.layer_h == 1080);
    CHECK(v.Contains(12) && v.Contains(12 + N - 1) && !v.Contains(11) && !v.Contains(12 + N));
    mrd::StabCache back;
    CHECK(mrd::StabCacheParse(blob.data(), blob.size(), &back) == mrd::StabCacheStatus::Ok);
    bool same = back.frames.size() == c.frames.size() && back.key == c.key && back.weak == c.weak;
    for (size_t i = 0; same && i < c.frames.size(); ++i)
        same = back.frames[i].ex == c.frames[i].ex && back.frames[i].ey == c.frames[i].ey &&
               back.frames[i].a == c.frames[i].a && back.frames[i].b == c.frames[i].b &&
               std::memcmp(back.frames[i].sig, c.frames[i].sig, mrd::kStabSigBytes) == 0;
    CHECK(same);
    std::vector<uint8_t> blob2;
    mrd::StabCacheSerialize(back, &blob2);
    CHECK(blob2 == blob);  // round trip is byte-exact
    {
        mrd::StabCacheFrame f;
        CHECK(v.Get(12 + 5, &f) && f.ex == c.frames[5].ex && std::memcmp(f.sig, c.frames[5].sig, 8) == 0);
        CHECK(!v.Get(11, &f) && !v.Get(12 + N, &f));
    }
    // A buffer larger than the data (a rounded-up handle) is fine; the header-only open agrees.
    {
        std::vector<uint8_t> big = blob;
        big.resize(blob.size() + 33, 0xAB);
        CHECK(mrd::StabCacheOpen(big.data(), big.size(), true, nullptr) == mrd::StabCacheStatus::Ok);
        CHECK(mrd::StabCacheOpen(blob.data(), blob.size(), false, nullptr) == mrd::StabCacheStatus::Ok);
    }
    // Empty: a valid header, nothing analysed, 64 bytes.
    {
        std::vector<uint8_t> e;
        mrd::StabCacheEmpty(&e);
        CHECK(e.size() == 64u);
        mrd::StabCacheView ev;
        CHECK(mrd::StabCacheOpen(e.data(), e.size(), true, &ev) == mrd::StabCacheStatus::Empty);
        CHECK(mrd::StabCacheKeep(mrd::StabCacheStatus::Empty));
        CHECK(!mrd::StabCacheUsable(ev, 0, 1));
        mrd::StabCache ec;
        CHECK(mrd::StabCacheParse(e.data(), e.size(), &ec) == mrd::StabCacheStatus::Empty && ec.frames.empty());
    }

    // Corruption and old / newer versions never crash and never read as an analysis.
    using S = mrd::StabCacheStatus;
    auto status = [&](const std::vector<uint8_t>& b, bool verify = true) {
        return mrd::StabCacheOpen(b.empty() ? nullptr : b.data(), b.size(), verify, nullptr);
    };
    auto fix_header_crc = [](std::vector<uint8_t>* b) {
        const uint32_t crc = mrd::StabCrc32(b->data(), 60);
        for (int i = 0; i < 4; ++i) (*b)[60 + (size_t)i] = (uint8_t)(crc >> (8 * i));
    };
    CHECK(status({}) == S::TooShort);
    CHECK(status(std::vector<uint8_t>(10, 0)) == S::TooShort);
    CHECK(status(std::vector<uint8_t>(64, 0)) == S::BadMagic);  // anything that is not ours
    CHECK(status(std::vector<uint8_t>(500, 0xFF)) == S::BadMagic);
    for (size_t cut : {(size_t)0, (size_t)1, (size_t)63, (size_t)64, (size_t)65, blob.size() - 24, blob.size() - 1}) {
        std::vector<uint8_t> t(blob.begin(), blob.begin() + (std::ptrdiff_t)cut);
        const S s = status(t);
        CHECK(s == S::TooShort || s == S::BadSize);
        CHECK(!mrd::StabCacheKeep(s));
    }
    for (size_t i = 0; i < 64; ++i) {  // every header byte (56..59 are reserved but covered by the header checksum)
        std::vector<uint8_t> t = blob;
        t[i] ^= 0x5A;
        CHECK(status(t) != S::Ok);
    }
    for (size_t i = 64; i < blob.size(); i += 5) {  // payload bytes (signatures included): the checksum sees every one
        std::vector<uint8_t> t = blob;
        t[i] ^= 0x01;
        CHECK(status(t) == S::BadCrc);
        CHECK(status(t, false) == S::Ok);  // the O(1) per-render open trusts what was verified once
    }
    {
        std::vector<uint8_t> t = blob;  // version 0 / a future version (header checksum fixed up)
        t[4] = 0;
        t[5] = 0;
        fix_header_crc(&t);
        CHECK(status(t) == S::BadVersion);
        CHECK(!mrd::StabCacheKeep(S::BadVersion));
        t[4] = 2;
        fix_header_crc(&t);
        CHECK(status(t) == S::NewerVersion);
        CHECK(mrd::StabCacheKeep(S::NewerVersion));  // left untouched for the newer plug-in
        t = blob;  // a count past the limit / a count the bytes do not hold
        t[20] = 0xFF;
        t[21] = 0xFF;
        t[22] = 0xFF;
        t[23] = 0x7F;
        fix_header_crc(&t);
        CHECK(status(t) == S::BadHeader);
        t = blob;
        t[20] = (uint8_t)(N + 5);
        fix_header_crc(&t);
        CHECK(status(t) == S::BadSize);
        t = blob;
        t[20] = 5;  // fewer frames than the checksum covers
        t[44] = 0;  // (weak <= count)
        fix_header_crc(&t);
        CHECK(status(t) == S::BadCrc);
        CHECK(status(t, false) == S::Ok);
    }
    {  // non-finite / absurd values with consistent checksums
        mrd::StabCache t = c;
        t.frames[5].ex = std::numeric_limits<float>::quiet_NaN();
        std::vector<uint8_t> tb;
        mrd::StabCacheSerialize(t, &tb);
        CHECK(status(tb) == S::BadValue);
        mrd::StabCacheView tv;
        CHECK(mrd::StabCacheOpen(tb.data(), tb.size(), false, &tv) == S::Ok);
        mrd::StabCacheFrame f;
        CHECK(!tv.Get(12 + 5, &f) && tv.Get(12 + 6, &f));  // the bad record is skipped, not read
        t = c;
        t.frames[9].a = 1e9f;
        mrd::StabCacheSerialize(t, &tb);
        CHECK(status(tb) == S::BadValue);
        t = c;
        t.frames[9].ey = 3e7f;
        mrd::StabCacheSerialize(t, &tb);
        CHECK(status(tb) == S::BadValue);
    }
    {  // byte soup
        std::mt19937 soup(99);
        int ok = 0;
        for (int it = 0; it < 4000; ++it) {
            std::vector<uint8_t> t((size_t)(soup() % 420));
            for (auto& b : t) b = (uint8_t)soup();
            if (t.size() >= 8 && it % 2 == 0) {  // a plausible start
                t[0] = 'M';
                t[1] = 'S';
                t[2] = 'T';
                t[3] = 'A';
                t[4] = 1;
                t[5] = 0;
                t[6] = 64;
                t[7] = 0;
            }
            if (status(t) == S::Ok) ++ok;
        }
        CHECK(ok == 0);
    }
    // Usable: the key and the motion mode.
    {
        mrd::StabCacheView uv;
        CHECK(mrd::StabCacheOpen(blob.data(), blob.size(), true, &uv) == S::Ok);  // motion 2
        CHECK(mrd::StabCacheUsable(uv, k0, 2));
        CHECK(mrd::StabCacheUsable(uv, k0, 1));  // rotation & scale analysis also serves translation
        CHECK(!mrd::StabCacheUsable(uv, k0 + 1, 2));
        mrd::StabCache t1 = c;
        t1.motion = 1;
        std::vector<uint8_t> tb;
        mrd::StabCacheSerialize(t1, &tb);
        CHECK(mrd::StabCacheOpen(tb.data(), tb.size(), true, &uv) == S::Ok);
        CHECK(mrd::StabCacheUsable(uv, k0, 1));
        CHECK(!mrd::StabCacheUsable(uv, k0, 2));  // a translation-only analysis cannot serve the turn
    }

    // Serves: the range, and the interior ends (an end that is not the layer's own).
    {
        mrd::StabCacheView sv;
        CHECK(mrd::StabCacheOpen(blob.data(), blob.size(), true, &sv) == S::Ok);  // frames 12 .. 51
        CHECK(!mrd::StabCacheServes(sv, 11, 0, 0, 100) && !mrd::StabCacheServes(sv, 52, 0, 0, 100));
        // first_frame 12 > 0: the start is interior, frames within the backward reach of it do not serve
        CHECK(!mrd::StabCacheServes(sv, 12, 4, 4, 100) && !mrd::StabCacheServes(sv, 15, 4, 4, 100));
        CHECK(mrd::StabCacheServes(sv, 16, 4, 4, 100));
        CHECK(mrd::StabCacheServes(sv, 12, 0, 4, 100));  // a window that only reaches forward does not mind
        // the end (51) is interior while the layer has 100 frames; unknown length (0) = the layer's own end
        CHECK(!mrd::StabCacheServes(sv, 51, 4, 4, 100) && !mrd::StabCacheServes(sv, 48, 4, 4, 100));
        CHECK(mrd::StabCacheServes(sv, 47, 4, 4, 100));
        CHECK(mrd::StabCacheServes(sv, 51, 4, 0, 100));  // past-only window: the end does not matter
        CHECK(mrd::StabCacheServes(sv, 51, 4, 4, 0) && mrd::StabCacheServes(sv, 51, 4, 4, 52));
        CHECK(!mrd::StabCacheServes(sv, 51, 4, 4, 53));  // the layer is longer by one frame: interior
        // a whole-layer analysis (first 0, count == length) serves every frame, ends included
        mrd::StabCache whole = c;
        whole.first_frame = 0;
        std::vector<uint8_t> wb;
        mrd::StabCacheSerialize(whole, &wb);
        mrd::StabCacheView wv;
        CHECK(mrd::StabCacheOpen(wb.data(), wb.size(), true, &wv) == S::Ok);
        CHECK(mrd::StabCacheServes(wv, 0, 8, 8, N) && mrd::StabCacheServes(wv, N - 1, 8, 8, N));
    }

    // The analysed path of a frame is the live path's formula over the stored poses: exact poses (pure
    // translations of known shifts) give the weighted mean of the neighbours' displacements.
    {
        mrd::StabCache p;
        p.first_frame = 0;
        p.layer_w = 640;
        p.layer_h = 360;
        p.motion = 1;
        const double X[9] = {0.0, 3.0, -2.0, 5.0, 1.0, 4.0, -1.0, 2.0, 0.5};
        p.frames.resize(9);
        for (int i = 0; i < 9; ++i) {
            p.frames[(size_t)i].ex = (float)X[i];
            p.frames[(size_t)i].ey = (float)(-2.0 * X[i]);
        }
        std::vector<uint8_t> pb;
        mrd::StabCacheSerialize(p, &pb);
        mrd::StabCacheView pv;
        CHECK(mrd::StabCacheOpen(pb.data(), pb.size(), true, &pv) == S::Ok);
        mrd::StabArgs a;
        int off[4] = {-2, -1, 1, 2};
        a.n = 4;
        const float w[4] = {1.f / 3.f, 2.f / 3.f, 2.f / 3.f, 1.f / 3.f};
        for (int k = 0; k < 4; ++k) a.w[k] = w[k];
        a.cur_w = 1.f;
        a.amount = 1.f;
        mrd::StabPathQuery q;
        q.frame = 4;
        q.off = off;
        q.ds = 0.5f;
        q.total_frames = 9;
        float mx, my, A, B;
        uint8_t sig[8];
        CHECK(mrd::StabAnalyzedPath(pv, q, a, &mx, &my, &A, &B, sig));
        double sw = 1.0, sx = 0.0;
        for (int k = 0; k < 4; ++k) {
            sw += w[k];
            sx += w[k] * (X[4 + off[k]] - X[4]);
        }
        CHECK_NEAR(mx, 0.5 * sx / sw, 1e-5);        // ds scales the translation
        CHECK_NEAR(my, -2.0 * 0.5 * sx / sw, 1e-5);
        CHECK(A == 0.f && B == 0.f);
        // a neighbour outside the range counts for nothing (live: no pixels there); frame 0 has none before it
        q.frame = 1;
        CHECK(mrd::StabAnalyzedPath(pv, q, a, &mx, &my, &A, &B, sig));  // first_frame 0: the start is the layer's own
        sw = 1.0;
        sx = 0.0;
        for (int k = 0; k < 4; ++k) {
            if (1 + off[k] < 0) continue;
            sw += w[k];
            sx += w[k] * (X[1 + off[k]] - X[1]);
        }
        CHECK_NEAR(mx, 0.5 * sx / sw, 1e-5);
        q.frame = 20;  // not in the cache
        CHECK(!mrd::StabAnalyzedPath(pv, q, a, &mx, &my, &A, &B, sig));
        // an out-of-range neighbour count is clamped, not read through
        a.n = 99;
        q.frame = 4;
        CHECK(mrd::StabAnalyzedPath(pv, q, a, &mx, &my, &A, &B, sig));
    }

    // The status line: every text fits AE's 31-character parameter name with the largest numbers.
    {
        mrd::StabCacheView sv;
        sv.count = 16384;
        sv.weak = 16384;
        char buf[64];
        for (int st = 0; st <= 9; ++st)
            for (int usable = 0; usable < 2; ++usable)
                for (int analyzed = 0; analyzed < 2; ++analyzed)
                    for (int in_range = 0; in_range < 2; ++in_range) {
                        mrd::StabCacheStatusText((mrd::StabCacheStatus)st, sv, usable != 0, analyzed != 0, in_range != 0, buf, sizeof buf);
                        CHECK(std::strlen(buf) <= 30);
                    }
        mrd::StabCacheStatusText(S::Ok, sv, true, true, true, buf, sizeof buf);
        CHECK(std::string(buf) == "Analyzed: 16384 fr, weak 16384");
        sv.weak = 0;
        mrd::StabCacheStatusText(S::Ok, sv, true, true, true, buf, sizeof buf);
        CHECK(std::string(buf) == "Analyzed: 16384 frames");
        mrd::StabCacheStatusText(S::Ok, sv, false, true, true, buf, sizeof buf);
        CHECK(std::string(buf) == "Out of date: using Live");
        mrd::StabCacheStatusText(S::Empty, sv, false, true, false, buf, sizeof buf);
        CHECK(std::string(buf) == "No analysis: using Live");
        char tiny[8];
        mrd::StabCacheStatusText(S::Ok, sv, true, true, true, tiny, sizeof tiny);  // truncated, terminated
        CHECK(std::strlen(tiny) == 7);
    }
}

void TestStabAnalysisRange() {
    auto rng = [](int total, int current, int* first, int* count) { mrd::StabAnalysisRange(total, current, first, count); };
    int f = -1, n = -1;
    rng(24, 3, &f, &n);
    CHECK(f == 0 && n == 24);
    rng(mrd::kStabCacheMaxFrames, 5000, &f, &n);  // exactly the cap: the whole layer
    CHECK(f == 0 && n == mrd::kStabCacheMaxFrames);
    rng(mrd::kStabCacheMaxFrames + 1, 0, &f, &n);
    CHECK(f == 0 && n == mrd::kStabCacheMaxFrames);
    rng(mrd::kStabCacheMaxFrames + 1, mrd::kStabCacheMaxFrames, &f, &n);  // clamped to the layer's end
    CHECK(f == 1 && n == mrd::kStabCacheMaxFrames);
    rng(40000, 20000, &f, &n);  // centred on the current frame
    CHECK(f == 20000 - mrd::kStabCacheMaxFrames / 2 && n == mrd::kStabCacheMaxFrames);
    rng(40000, 100, &f, &n);
    CHECK(f == 0);
    rng(40000, 39999, &f, &n);
    CHECK(f == 40000 - mrd::kStabCacheMaxFrames);
    rng(40000, -50, &f, &n);
    CHECK(f == 0);
    rng(2000000000, 2000000000, &f, &n);  // no int overflow near the limits of the type
    CHECK(f == 2000000000 - mrd::kStabCacheMaxFrames && n == mrd::kStabCacheMaxFrames);
    rng(0, 0, &f, &n);
    CHECK(n == 0);
    rng(-5, 0, &f, &n);
    CHECK(n == 0);
}

void TestStabSignature() {
    const int W = 128, H = 72;
    // Byte layout: a picture whose 16 cells have known mean luma. Cell (ci, cj) of value 16 * (cj * 4 + ci) + 8 -> code cj * 4 + ci.
    {
        StabImg<mrd::Px8> im(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const int cell = (y * 4 / H) * 4 + (x * 4 / W);
                const uint8_t v = (uint8_t)(16 * cell + 8);
                im.px[(size_t)y * W + x] = mrd::Px8{255, v, v, v};
            }
        uint8_t sig[8];
        mrd::StabSigCompute(im.cview(), W, H, 0, 0, sig);
        // code of cell c = c; nibble c in byte c / 2, low nibble for even c: bytes 0x10, 0x32, 0x54, ... 0xFE
        for (int b = 0; b < 8; ++b) CHECK(sig[b] == (uint8_t)((2 * b) | ((2 * b + 1) << 4)));
        // the same picture placed anywhere in a bigger view gives the same signature (layer window)
        StabImg<mrd::Px8> big(W + 40, H + 30);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) big.px[(size_t)(y + 30) * (W + 40) + (x + 40)] = im.px[(size_t)y * W + x];
        uint8_t sig2[8];
        mrd::StabSigCompute(big.cview(), W, H, -40, -30, sig2);
        CHECK(std::memcmp(sig, sig2, 8) == 0);
        // a luma plane gives the signature of the pixels it was made from
        std::vector<uint8_t> plane((size_t)W * H);
        mrd::StabQPlane(im.cview(), W, H, 0, 0, plane.data(), W);
        std::vector<mrd::PxQ> pq((size_t)W * H);
        for (size_t i = 0; i < pq.size(); ++i) pq[i] = {plane[i]};
        uint8_t sig3[8];
        mrd::StabSigCompute(mrd::ConstView<mrd::PxQ>{pq.data(), W, H, W}, W, H, 0, 0, sig3);
        CHECK(std::memcmp(sig, sig3, 8) == 0);
    }

    // The match rules.
    {
        uint8_t a[8], b[8];
        for (int i = 0; i < 8; ++i) a[i] = b[i] = 0x77;
        CHECK(mrd::StabSigMatch(a, b));
        auto set = [&](int cell, int code) { b[cell >> 1] = (uint8_t)((b[cell >> 1] & ~(15 << ((cell & 1) * 4))) | (code << ((cell & 1) * 4))); };
        for (int c = 0; c < 16; ++c) set(c, 8);  // every cell one code off: fine (bit depth / resolution rounding)
        CHECK(mrd::StabSigMatch(a, b));
        for (int c = 0; c < 3; ++c) set(c, 9);   // three cells two off: excess 3, still fine
        CHECK(mrd::StabSigMatch(a, b));
        set(3, 9);                               // a fourth: excess 4
        CHECK(!mrd::StabSigMatch(a, b));
        for (int c = 0; c < 16; ++c) set(c, 7);
        set(5, 3);                               // one cell four off
        CHECK(!mrd::StabSigMatch(a, b));
        set(5, 4);                               // three off: excess 2
        CHECK(mrd::StabSigMatch(a, b));
    }

    // The same picture is recognized at every depth and resolution; other pictures are not.
    {
        const StabImg<PxF> f32 = StabShaken<PxF>(W, H, 3.f, -2.f, 0.f, 1.f);
        const StabImg<mrd::Px8> f8 = StabShaken<mrd::Px8>(W, H, 3.f, -2.f, 0.f, 1.f);
        const StabImg<mrd::Px16> f16 = StabShaken<mrd::Px16>(W, H, 3.f, -2.f, 0.f, 1.f);
        uint8_t s32[8], s8[8], s16[8];
        mrd::StabSigCompute(f32.cview(), W, H, 0, 0, s32);
        mrd::StabSigCompute(f8.cview(), W, H, 0, 0, s8);
        mrd::StabSigCompute(f16.cview(), W, H, 0, 0, s16);
        CHECK(mrd::StabSigMatch(s32, s8) && mrd::StabSigMatch(s32, s16));
        // half and quarter resolution: the texture sampled at a coarser grid (same content, fewer pixels)
        for (int div : {2, 4}) {
            StabImg<PxF> lo(W / div, H / div);
            for (int y = 0; y < lo.h; ++y)
                for (int x = 0; x < lo.w; ++x) {
                    // the full-resolution picture box-filtered (what a lower preview resolution shows)
                    float sum = 0.f;
                    for (int j = 0; j < div; ++j)
                        for (int i = 0; i < div; ++i) sum += f32.px[(size_t)(y * div + j) * W + (x * div + i)].red;
                    const float m = sum / (float)(div * div);
                    lo.px[(size_t)y * lo.w + x] = PxF{1.f, m, m * 0.9f, 1.f - 0.5f * m};
                }
            uint8_t slo[8];
            mrd::StabSigCompute(lo.cview(), lo.w, lo.h, 0, 0, slo);
            CHECK(mrd::StabSigMatch(s32, slo));
        }
        // another clip (a different texture seed), the same one brightened by half, a flat grey, black
        StabImg<PxF> other(W, H), bright(W, H), grey(W, H), black(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float v = StabTexture((float)x * 1.7f + 400.f, (float)y * 1.3f - 90.f);
                other.px[(size_t)y * W + x] = PxF{1.f, v, v * 0.9f, 1.f - 0.5f * v};
                const PxF& p = f32.px[(size_t)y * W + x];
                bright.px[(size_t)y * W + x] = PxF{1.f, p.red * 1.5f, p.green * 1.5f, p.blue * 1.5f};
                grey.px[(size_t)y * W + x] = PxF{1.f, 0.5f, 0.5f, 0.5f};
                black.px[(size_t)y * W + x] = PxF{1.f, 0.f, 0.f, 0.f};
            }
        uint8_t so[8], sb[8], sg[8], sk[8];
        mrd::StabSigCompute(other.cview(), W, H, 0, 0, so);
        mrd::StabSigCompute(bright.cview(), W, H, 0, 0, sb);
        mrd::StabSigCompute(grey.cview(), W, H, 0, 0, sg);
        mrd::StabSigCompute(black.cview(), W, H, 0, 0, sk);
        // This texture's 4 x 4 thumbnail is nearly flat (codes 8..10: no coarse layout), so only the absolute rule can
        // judge it: brightened by half it no longer matches and the frame falls back to Live (safe).
        CHECK(!mrd::StabSigMatch(s32, sb));
        {
            // A picture with a coarse layout, as real footage has (bright top, dark bottom, a highlight right of centre):
            // an exposure / grade change above the effect keeps the analysis (the gain / offset rule: the motion it
            // describes did not change); an inverted picture (negative gain), the mirrored layout or another layout do not.
            auto scene = [&](float x, float y, bool mirror) {
                const float u = mirror ? (float)W - 1.f - x : x;
                const float bx = (u - 0.72f * W) / (0.16f * W), by = (y - 0.58f * H) / (0.16f * W);
                return 0.72f - 0.5f * y / (float)H + 0.25f * std::exp(-0.5f * (bx * bx + by * by)) +
                       0.06f * (StabTexture(u * 1.3f, y * 1.3f) - 0.5f);
            };
            StabImg<PxF> base(W, H), bri(W, H), dim(W, H), lift(W, H), inv(W, H), mir(W, H), oth(W, H);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const float v = scene((float)x, (float)y, false), m = scene((float)x, (float)y, true);
                    const float o = 0.3f + 0.45f * (float)x / (float)W + 0.06f * (StabTexture((float)y, (float)x) - 0.5f);
                    auto px = [](float g) { return PxF{1.f, g, g, g}; };
                    const size_t i = (size_t)y * W + x;
                    base.px[i] = px(v);
                    bri.px[i] = px(v * 1.3f);
                    dim.px[i] = px(v * 0.6f);
                    lift.px[i] = px(0.1f + 0.75f * v);
                    inv.px[i] = px(1.f - v);
                    mir.px[i] = px(m);
                    oth.px[i] = px(o);
                }
            uint8_t s0[8], s1[8], s2[8], s3[8], s4[8], s5[8], s6[8];
            mrd::StabSigCompute(base.cview(), W, H, 0, 0, s0);
            mrd::StabSigCompute(bri.cview(), W, H, 0, 0, s1);
            mrd::StabSigCompute(dim.cview(), W, H, 0, 0, s2);
            mrd::StabSigCompute(lift.cview(), W, H, 0, 0, s3);
            mrd::StabSigCompute(inv.cview(), W, H, 0, 0, s4);
            mrd::StabSigCompute(mir.cview(), W, H, 0, 0, s5);
            mrd::StabSigCompute(oth.cview(), W, H, 0, 0, s6);
            auto codes = [](const uint8_t* g) { std::string t; for (int c = 0; c < 16; ++c) { t += std::to_string((g[c >> 1] >> ((c & 1) * 4)) & 15); t += c % 4 == 3 ? " | " : ","; } return t; };
            std::printf("  stab signature, layout scene: base %s\n    bright %s dim %s lift %s\n    inverted %s mirrored %s other %s\n",
                        codes(s0).c_str(), codes(s1).c_str(), codes(s2).c_str(), codes(s3).c_str(), codes(s4).c_str(),
                        codes(s5).c_str(), codes(s6).c_str());
            CHECK(mrd::StabSigMatch(s0, s1));   // 1.3 x exposure
            CHECK(mrd::StabSigMatch(s0, s2));   // 0.6 x exposure
            CHECK(mrd::StabSigMatch(s2, s0));   // and back
            CHECK(mrd::StabSigMatch(s0, s3));   // a lifted, flattened grade
            CHECK(!mrd::StabSigMatch(s0, s4));  // inverted: negative gain
            CHECK(!mrd::StabSigMatch(s0, s5));  // the mirrored layout
            CHECK(!mrd::StabSigMatch(s0, s6));  // another layout
            CHECK(!mrd::StabSigMatch(s1, s5) && !mrd::StabSigMatch(s2, s6));  // ... also at another exposure
        }
        CHECK(!mrd::StabSigMatch(sg, sk));
        CHECK(!mrd::StabSigMatch(s32, sk));
        CHECK(mrd::StabSigMatch(sk, sk));
        (void)so;  // (a different texture of the same statistics is a similar-looking clip: not distinguishable, by design)
    }
    // Distinct pictures: a left-to-right ramp vs a top-to-bottom ramp, a bright disc vs a dark disc.
    {
        StabImg<PxF> ax(W, H), ay(W, H), disc(W, H), inv(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float u = (float)x / W, v = (float)y / H;
                ax.px[(size_t)y * W + x] = PxF{1.f, u, u, u};
                ay.px[(size_t)y * W + x] = PxF{1.f, v, v, v};
                const bool in = std::hypot(u - 0.5f, (v - 0.5f) * 0.56f) < 0.25f;
                disc.px[(size_t)y * W + x] = PxF{1.f, in ? 0.9f : 0.1f, in ? 0.9f : 0.1f, in ? 0.9f : 0.1f};
                inv.px[(size_t)y * W + x] = PxF{1.f, in ? 0.1f : 0.9f, in ? 0.1f : 0.9f, in ? 0.1f : 0.9f};
            }
        uint8_t sx[8], sy[8], sd[8], si[8];
        mrd::StabSigCompute(ax.cview(), W, H, 0, 0, sx);
        mrd::StabSigCompute(ay.cview(), W, H, 0, 0, sy);
        mrd::StabSigCompute(disc.cview(), W, H, 0, 0, sd);
        mrd::StabSigCompute(inv.cview(), W, H, 0, 0, si);
        CHECK(!mrd::StabSigMatch(sx, sy));
        CHECK(!mrd::StabSigMatch(sd, si));
        CHECK(mrd::StabSigMatch(sx, sx));
    }
}

// ---- the analyzer end to end: synthetic shaky footage, Analyzed against Live --------------------------------------

struct StabScene {
    const char* name;
    int W = 128, H = 72, N = 90;
    float contrast = 1.f, noise8 = 0.f;  // texture contrast about mid grey; rms noise in 8-bit levels
    int motion = 1;
    double roll = 0.0;                   // rms roll (rad)
    float box = 0.f;                     // a textured box moving across the picture (half size / picture size)
    int black0 = -1, black1 = -1;        // frames [black0, black1) are black
};

struct StabSceneResult {
    double live_rms = 0.0, an_rms = 0.0, nothing_rms = 0.0, an_max = 0.0, live_max = 0.0;
    int weak = 0, frames = 0;
    std::vector<uint8_t> blob;
    mrd::StabAnalysisStats stats;
};

// Frame planes of the scene: the texture shaken by an AR(1) walk of sd 2 px, noise, contrast, an optional moving box.
std::vector<std::vector<uint8_t>> StabScenePlanes(const StabScene& sc, std::vector<double>* sx, std::vector<double>* sy,
                                                  std::vector<double>* th) {
    std::mt19937 rng(12345);
    std::normal_distribution<double> g(0.0, 1.0);
    sx->assign((size_t)sc.N, 0.0);
    *sy = *sx;
    *th = *sx;
    double x = 0, y = 0, t = 0;
    for (int i = 0; i < sc.N; ++i) {
        x = 0.9 * x + 0.87 * g(rng);
        y = 0.9 * y + 0.87 * g(rng);
        t = 0.9 * t + sc.roll * 0.436 * g(rng);
        (*sx)[(size_t)i] = x;
        (*sy)[(size_t)i] = y;
        (*th)[(size_t)i] = t;
    }
    std::vector<std::vector<uint8_t>> planes;
    for (int i = 0; i < sc.N; ++i) {
        std::vector<uint8_t> q((size_t)sc.W * sc.H, 0);
        if (i < sc.black0 || i >= sc.black1) {
            StabImg<PxF> im = StabShaken<PxF>(sc.W, sc.H, (float)(*sx)[(size_t)i], (float)(*sy)[(size_t)i], (float)(*th)[(size_t)i], 1.f,
                                              sc.contrast, sc.noise8 / 255.f, (uint32_t)i);
            if (sc.box > 0.f) {
                const float ox = 0.7f * (float)i - 30.f;
                for (int yy = 0; yy < sc.H; ++yy)
                    for (int xx = 0; xx < sc.W; ++xx) {
                        const float bx = xx + 0.5f - sc.W * 0.5f - ox, by = yy + 0.5f - sc.H * 0.5f;
                        if (std::fabs(bx) < sc.box * sc.W && std::fabs(by) < sc.box * sc.H) {
                            const float v = 0.5f + (StabTexture(bx * 1.3f + 500.f, by * 1.3f - 300.f) - 0.5f) * sc.contrast;
                            im.px[(size_t)yy * sc.W + xx] = PxF{1.f, v, v * 0.9f, 1.f - 0.5f * v};
                        }
                    }
            }
            mrd::StabQPlane(im.cview(), sc.W, sc.H, 0, 0, q.data(), sc.W);
        }
        planes.push_back(std::move(q));
    }
    return planes;
}

// Reverse-order "parallel" runner: jobs may run in any order and from any thread; the result must not depend on it.
void StabReverseParallel(int count, void (*job)(int, void*), void* ctx) {
    for (int i = count - 1; i >= 0; --i) job(i, ctx);
}

void StabReport(const StabScene& sc, const StabSceneResult& r) {
    std::printf("  stabilize analysis, %-22s path error rms (px): Live %.3f, Analyzed %.3f (do nothing %.3f); weak %d / %d; %zu bytes\n",
                sc.name, r.live_rms, r.an_rms, r.nothing_rms, r.weak, r.frames, r.blob.size());
}

StabSceneResult StabRunScene(const StabScene& sc, bool reverse = false) {
    StabSceneResult R;
    std::vector<double> sx, sy, th;
    const auto planes = StabScenePlanes(sc, &sx, &sy, &th);
    mrd::StabAnalyzerConfig cfg;
    cfg.lw = sc.W;
    cfg.lh = sc.H;
    cfg.search_range = 12;
    cfg.motion = sc.motion;
    if (reverse) cfg.parallel = StabReverseParallel;
    mrd::StabAnalyzer an(cfg);
    for (int i = 0; i < sc.N; ++i) {
        const mrd::ConstView<mrd::PxQ> v{reinterpret_cast<const mrd::PxQ*>(planes[(size_t)i].data()), sc.W, sc.H, sc.W};
        uint8_t sig[8];
        mrd::StabSigCompute(v, sc.W, sc.H, 0, 0, sig);
        an.Add(planes[(size_t)i].data(), sc.W, sig);
    }
    mrd::StabCache cache;
    an.Finish(&cache, &R.stats);
    cache.layer_w = sc.W;
    cache.layer_h = sc.H;
    mrd::StabCacheSerialize(cache, &R.blob);
    mrd::StabCacheView view;
    CHECK(mrd::StabCacheOpen(R.blob.data(), R.blob.size(), true, &view) == mrd::StabCacheStatus::Ok);
    R.weak = (int)view.weak;
    R.frames = (int)view.count;
    const int K = 4;
    int off[8], n = 0;
    for (int k = -K; k <= K; ++k)
        if (k != 0) off[n++] = k;
    double l2 = 0, a2 = 0, z2 = 0;
    int cnt = 0;
    for (int f = 0; f < sc.N; ++f) {
        mrd::StabArgs a;
        a.lw = sc.W;
        a.lh = sc.H;
        a.r = 12;
        a.motion = sc.motion;
        a.n = n;
        double sw = 1.0, tx = 0, ty = 0;
        for (int k = 0; k < n; ++k) {
            const int g = f + off[k];
            a.w[k] = (g >= 0 && g < sc.N) ? (float)(K + 1 - std::abs(off[k])) / (float)(K + 1) : 0.f;
            if (a.w[k] == 0.f) continue;
            tx += a.w[k] * (sx[(size_t)g] - sx[(size_t)f]);
            ty += a.w[k] * (sy[(size_t)g] - sy[(size_t)f]);
            sw += a.w[k];
        }
        tx /= sw;
        ty /= sw;
        mrd::StabMotion mo[8];
        const mrd::ConstView<mrd::PxQ> cur{reinterpret_cast<const mrd::PxQ*>(planes[(size_t)f].data()), sc.W, sc.H, sc.W};
        for (int k = 0; k < n; ++k) {
            if (a.w[k] == 0.f) continue;
            const mrd::ConstView<mrd::PxQ> fr{reinterpret_cast<const mrd::PxQ*>(planes[(size_t)(f + off[k])].data()), sc.W, sc.H, sc.W};
            mo[k] = mrd::StabMeasure(cur, fr, a, 0, 0, 0, 0);
        }
        float lmx, lmy, lA, lB;
        mrd::StabPathFromMotions(mo, a, &lmx, &lmy, &lA, &lB);
        mrd::StabPathQuery q;
        q.frame = f;
        q.off = off;
        q.ds = 1.f;
        q.total_frames = sc.N;
        float amx, amy, aA, aB;
        uint8_t sg[8];
        if (!mrd::StabAnalyzedPath(view, q, a, &amx, &amy, &aA, &aB, sg)) {
            CHECK(false);
            continue;
        }
        const double el = std::hypot(lmx - tx, lmy - ty), ea = std::hypot(amx - tx, amy - ty);
        l2 += el * el;
        a2 += ea * ea;
        z2 += tx * tx + ty * ty;
        R.live_max = std::max(R.live_max, el);
        R.an_max = std::max(R.an_max, ea);
        ++cnt;
    }
    R.live_rms = std::sqrt(l2 / cnt);
    R.an_rms = std::sqrt(a2 / cnt);
    R.nothing_rms = std::sqrt(z2 / cnt);  // the error of a path that does nothing: the size of the correction itself
    StabReport(sc, R);
    return R;
}

void TestStabAnalysis() {
    // Clean footage: both are accurate, and the analysis is at least as good.
    StabScene clean;
    clean.name = "clean";
    const StabSceneResult c = StabRunScene(clean);
    CHECK(c.frames == clean.N && c.weak == 0);
    CHECK(c.an_rms < 0.03 && c.an_rms <= c.live_rms + 0.003);
    CHECK(c.blob.size() == 64u + 24u * (size_t)clean.N);

    // Noisy, low-contrast footage: measuring across strides and solving once beats Live's per-frame averages.
    StabScene noisy;
    noisy.name = "contrast .15 noise 4";
    noisy.contrast = 0.15f;
    noisy.noise8 = 4.f;
    const StabSceneResult n1 = StabRunScene(noisy);
    CHECK(n1.live_rms > 0.04);                    // a hard scene for Live too (otherwise the test says nothing)
    CHECK(n1.an_rms < n1.live_rms);               // better than Live
    CHECK(n1.an_rms < 0.9 * n1.live_rms);
    CHECK(n1.weak == 0);
    // ... and the analysis does not depend on the order the passes of a frame ran in (a thread schedule).
    const StabSceneResult n2 = StabRunScene(noisy, true);
    CHECK(n1.blob == n2.blob);

    // A scene a match cannot be found in (noise, contrast so low there is no texture to speak of): Live's wrong peaks move
    // the picture around; the analysis moves it less than not stabilizing at all would have left, says so (all frames
    // weak) and never makes it worse than doing nothing.
    StabScene hopeless;
    hopeless.name = "no texture";
    hopeless.contrast = 0.f;
    hopeless.noise8 = 8.f;
    const StabSceneResult h = StabRunScene(hopeless);
    CHECK(h.live_rms > 2.0 * h.nothing_rms);      // Live: several times worse than leaving it alone
    CHECK(h.an_rms <= h.nothing_rms * 1.05);      // the analysis: no worse than nothing
    CHECK(h.weak == h.frames);                    // and honest about it

    // A black stretch (a cut to black and back): the path is carried across it, the frames in it are flagged weak, none else.
    StabScene cut;
    cut.name = "black stretch";
    cut.noise8 = 2.f;
    cut.black0 = 40;
    cut.black1 = 52;
    const StabSceneResult b = StabRunScene(cut);
    CHECK(b.weak >= 12 && b.weak <= 14);
    CHECK(b.an_rms < 0.5 * b.live_rms);           // Live matches the black frames against the picture: garbage

    // Something moving through the shot (a textured box): the robust weights keep the camera's motion.
    StabScene box;
    box.name = "moving box";
    box.noise8 = 3.f;
    box.box = 0.18f;
    const StabSceneResult m = StabRunScene(box);
    CHECK(m.an_rms < 0.2 && m.an_rms <= m.live_rms + 0.01);

    // Rotation & scale: a rolling camera is followed (turn and scale per frame are stored).
    StabScene roll;
    roll.name = "roll";
    roll.motion = 2;
    roll.roll = 0.01;
    roll.noise8 = 3.f;
    const StabSceneResult r = StabRunScene(roll);
    CHECK(r.an_rms < 0.06 && r.an_rms <= r.live_rms + 0.005);

    // An analyzer fed nothing, one frame, frames without pixels: no crash, no analysis worth the name.
    {
        mrd::StabAnalyzerConfig cfg;
        cfg.lw = 64;
        cfg.lh = 48;
        mrd::StabAnalyzer a0(cfg);
        mrd::StabCache out;
        a0.Finish(&out, nullptr);
        CHECK(out.frames.empty());
        mrd::StabAnalyzer a1(cfg);
        const uint8_t sig[8] = {};
        a1.Add(nullptr, 0, sig);
        a1.Add(nullptr, 0, sig);
        a1.Finish(&out, nullptr);
        CHECK(out.frames.size() == 2 && out.frames[1].ex == 0.f && out.weak == 2);
        mrd::StabAnalyzerConfig bad = cfg;
        bad.lw = 0;
        mrd::StabAnalyzer a2(bad);
        std::vector<uint8_t> px(16, 1);
        a2.Add(px.data(), 4, sig);
        a2.Add(px.data(), 4, sig);
        a2.Finish(&out, nullptr);
        CHECK(out.frames.size() == 2);
    }
}

// ---- StabRender with an analysed path --------------------------------------------------------------------------

void TestStabilizeInfo() {
    const int W = 80, H = 56, r = 6;
    mrd::StabArgs a;
    a.lw = W;
    a.lh = H;
    a.r = r;
    // The vectorizable S tables are the generic StabSad's integers, whole grid and quarters, whatever the pictures.
    std::mt19937 rng(3);
    for (int trial = 0; trial < 6; ++trial) {
        std::vector<mrd::PxQ> pc((size_t)W * H), pf((size_t)W * H);
        for (size_t i = 0; i < pc.size(); ++i) {
            pc[i] = {(uint8_t)(trial == 0 ? 128 : (trial == 1 ? (i % 7) * 30 : (rng() & 0xFF)))};
            pf[i] = {(uint8_t)(trial == 0 ? 128 : (trial == 2 ? 0 : (rng() & 0xFF)))};
        }
        const mrd::ConstView<mrd::PxQ> vc{pc.data(), W, H, W}, vf{pf.data(), W, H, W};
        for (int gxy = 0; gxy < 2; ++gxy) {
            a.gx = gxy ? 12 : 24;
            a.gy = gxy ? 9 : 16;  // an odd grid height: the quarters differ in size
            for (bool turn : {false, true}) {
                std::vector<int> tabs;
                mrd::StabSadTablesQ(vc, vf, a, r, turn, &tabs);
                const int n = 2 * r + 1;
                bool same = tabs.size() == (size_t)(turn ? 4 : 1) * n * n;
                for (int q = 0; same && q < (turn ? 4 : 1); ++q) {
                    int i0 = 0, i1 = a.gx, j0 = 0, j1 = a.gy;
                    if (turn) mrd::StabQuarter(a, q, &i0, &i1, &j0, &j1);
                    for (int j = 0; same && j < n; ++j)
                        for (int i = 0; same && i < n; ++i)
                            same = tabs[((size_t)q * n + j) * n + i] ==
                                   mrd::StabSad(vc, vf, a, r, 0, 0, 0, 0, i - r, j - r, i0, i1, j0, j1);
                }
                CHECK(same);
            }
        }
    }
    // What a measurement says about itself (the weights the analysis gives it).
    a.gx = 24;
    a.gy = 16;
    a.r = 8;
    auto plane = [&](float tx, float ty, float contrast, float noise, uint32_t seed) {
        const StabImg<PxF> im = StabShaken<PxF>(W, H, tx, ty, 0.f, 1.f, contrast, noise, seed);
        std::vector<mrd::PxQ> q((size_t)W * H);
        std::vector<uint8_t> bytes((size_t)W * H);
        mrd::StabQPlane(im.cview(), W, H, 0, 0, bytes.data(), W);
        for (size_t i = 0; i < q.size(); ++i) q[i] = {bytes[i]};
        return q;
    };
    auto measure = [&](const std::vector<mrd::PxQ>& c, const std::vector<mrd::PxQ>& f, mrd::StabInfo* info) {
        return mrd::StabMeasure(mrd::ConstView<mrd::PxQ>{c.data(), W, H, W}, mrd::ConstView<mrd::PxQ>{f.data(), W, H, W}, a, 0, 0, 0, 0, info);
    };
    {
        const auto c = plane(0, 0, 1.f, 0.f, 1), f = plane(2.5f, -1.5f, 1.f, 0.f, 2);
        mrd::StabInfo info;
        const mrd::StabMotion m = measure(c, f, &info);
        CHECK_NEAR(m.dx, 2.5f, 0.1);
        CHECK_NEAR(m.dy, -1.5f, 0.1);
        CHECK(info.z > 6.5f && info.basin < 0.4f);                  // a real, sharp match
        CHECK(info.std_cur > 8.f && info.std_f > 8.f);              // textured frames
        CHECK(info.jxx > 1000.0 && info.jyy > 1000.0);              // information in both axes, high for a clean match
        CHECK(info.jxx * info.jyy - info.jxy * info.jxy > 0.0);     // positive definite
        CHECK(info.sigma_e > 0.f && info.sigma_e < 3.f);
        mrd::StabMotion m2 = measure(c, f, nullptr);                // asking for the info changes nothing else
        CHECK(m2.dx == m.dx && m2.dy == m.dy);
    }
    {
        const auto c = plane(0, 0, 0.f, 0.03f, 5), f = plane(0, 0, 0.f, 0.03f, 6);  // noise and nothing else
        mrd::StabInfo info;
        measure(c, f, &info);
        CHECK(info.z < 4.5f && info.basin > 0.6f);                  // no peak worth the name
    }
    {
        std::vector<mrd::PxQ> flat((size_t)W * H, mrd::PxQ{90}), c = plane(0, 0, 1.f, 0.f, 1);
        mrd::StabInfo info;
        measure(flat, flat, &info);
        CHECK(info.jxx == 0.0 && info.jyy == 0.0 && info.std_cur < 0.01f && info.std_f < 0.01f);  // nothing to match
        measure(c, flat, &info);                                    // a textured frame against a flat one
        CHECK(info.jxx == 0.0 && info.jyy == 0.0 && info.std_f < 0.01f && info.basin == 1.f);
        measure(flat, c, &info);                                    // and the other way round
        CHECK(info.std_cur < 0.01f);
    }
    {  // nearly one-dimensional texture (stripes, a faint tilt): the information is along their normal
        std::vector<mrd::PxQ> c((size_t)W * H), f((size_t)W * H);
        auto stripe = [](double x, double y) { return (uint8_t)(128 + 80 * std::sin(0.25 * x + 0.02 * y + 0.3 * std::sin(0.11 * x))); };
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                c[(size_t)y * W + x] = {stripe(x, y)};
                f[(size_t)y * W + x] = {stripe(x - 1.0, y)};
            }
        mrd::StabInfo info;
        const mrd::StabMotion m = measure(c, f, &info);
        CHECK_NEAR(m.dx, 1.0, 0.25);
        CHECK(info.jxx > 50.0 * info.jyy);  // x pinned far harder than y
    }
}

void TestStabilizePreset() {
    const int W = 96, H = 72;
    const StabImg<PxF> cur = StabShaken<PxF>(W, H, 0, 0, 0, 1);
    const StabImg<PxF> f0 = StabShaken<PxF>(W, H, 3.f, -2.f, 0, 1), f1 = StabShaken<PxF>(W, H, -5.25f, 4.5f, 0, 1);
    const mrd::ConstView<PxF> fr[2] = {f0.cview(), f1.cview()};
    mrd::StabArgs a;
    a.n = 2;
    a.w[0] = 1.f;
    a.w[1] = 0.75f;
    a.r = 8;
    a.lw = W;
    a.lh = H;
    uint8_t sig[8];
    mrd::StabSigCompute(cur.cview(), W, H, 0, 0, sig);

    StabImg<PxF> live(W, H), pre(W, H), exact(W, H), rej(W, H), other(W, H);
    CHECK(mrd::StabRender(cur.cview(), fr, live.view(), a) == mrd::kStabLive);
    mrd::StabArgs b = a;
    b.preset = 1;
    b.pre_mx = 0.37f;
    b.pre_my = -0.81f;
    b.pre_a = 0.01f;
    b.pre_b = -0.004f;
    b.motion = 2;
    // The preset path IS the resample of the given path (no matching, so no neighbour frames are read: give none).
    const mrd::ConstView<PxF> none[1] = {};
    CHECK(mrd::StabRender(cur.cview(), none, pre.view(), b) == mrd::kStabPreset);
    mrd::StabApply(cur.cview(), exact.view(), b, 0.37f, -0.81f, 0.01f, -0.004f);
    bool same = true;
    for (size_t i = 0; i < pre.px.size(); ++i) same = same && pre.px[i].green == exact.px[i].green;
    CHECK(same);
    // With a signature check: the frame it was made from passes, another picture is rejected and matched live.
    b.sig_check = 1;
    std::memcpy(b.sig, sig, 8);
    CHECK(mrd::StabRender(cur.cview(), fr, pre.view(), b) == mrd::kStabPreset);
    same = true;
    for (size_t i = 0; i < pre.px.size(); ++i) same = same && pre.px[i].green == exact.px[i].green;
    CHECK(same);
    StabImg<PxF> swapped(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = (float)x / W;  // a different clip entirely
            swapped.px[(size_t)y * W + x] = PxF{1.f, v, v, v};
        }
    mrd::StabArgs c = b;
    c.motion = 1;
    c.pre_a = c.pre_b = 0.f;
    CHECK(mrd::StabRender(swapped.cview(), fr, rej.view(), c) == mrd::kStabPresetRejected);
    mrd::StabArgs d = a;  // the same picture, matched live: what the rejected render must equal
    CHECK(mrd::StabRender(swapped.cview(), fr, other.view(), d) == mrd::kStabLive);
    same = true;
    for (size_t i = 0; i < rej.px.size(); ++i) same = same && rej.px[i].green == other.px[i].green;
    CHECK(same);
    // sig_check off: the preset is used whatever the picture.
    c.sig_check = 0;
    CHECK(mrd::StabRender(swapped.cview(), fr, rej.view(), c) == mrd::kStabPreset);
}


void TestColorSpace() {
    // 18% grey's code value under each curve (vendor / OCIO references).
    struct K {
        int tf;
        float v;
    };
    const K k18[] = {{mrd::kTfSrgb, 0.4613561f},  {mrd::kTfAcescct, 0.4135884f},  {mrd::kTfAcescc, 0.4135884f},
                     {mrd::kTfLogC3, 0.3910068f}, {mrd::kTfLogC4, 0.2783958f},    {mrd::kTfSLog3, 0.4105572f},
                     {mrd::kTfVLog, 0.4233114f},  {mrd::kTfLog3G10, 0.3333329f},  {mrd::kTfCLog3, 0.3433894f},
                     {mrd::kTfCLog2, 0.3982547f}, {mrd::kTfFLog, 0.4593185f},     {mrd::kTfAppleLog, 0.4882725f},
                     {mrd::kTfDaVinci, 0.3360433f}};
    for (const K& k : k18) CHECK_NEAR(mrd::CsEncode(k.tf, 0.18f), k.v, 2e-6);
    CHECK_NEAR(mrd::CsEncode(mrd::kTfPq, 1.f), 0.5080784f, 2e-6);  // 100 nits
    CHECK_NEAR(mrd::CsEncode(mrd::kTfHlg, 0.25f), 0.5f, 1e-6);
    CHECK_NEAR(mrd::CsEncode(mrd::kTfGamma24, 0.5f), std::pow(0.5f, 1.f / 2.4f), 1e-6);
    // Every curve inverts, through black, the toes, mid grey and highlights
    // (negatives too, except where a curve floors: ACEScc at 0, Apple Log below R_0).
    const float xs[] = {-0.05f, -0.004f, 0.f, 0.001f, 0.005f, 0.02f, 0.18f, 0.9f, 4.f, 30.f};
    for (int tf = 0; tf < mrd::kTfCount; ++tf)
        for (float x : xs) {
            if (tf == mrd::kTfAcescc && x <= 0.f) continue;
            if (tf == mrd::kTfAppleLog && x < -0.0564f) continue;
            const float back = mrd::CsDecode(tf, mrd::CsEncode(tf, x));
            CHECK_NEAR(back, x, 1e-4 * std::max(1.f, std::fabs(x)));
        }
    CHECK(mrd::CsEncode(mrd::kTfAcescc, -1.f) == mrd::CsEncode(mrd::kTfAcescc, 0.f));
    // Gamut matrices: the published sRGB -> ACEScg (Bradford), ACES AP0 -> AP1
    // and the sRGB -> XYZ matrix derived from the Rec.709 chromaticities.
    double m[9], n[9];
    mrd::CsGamutMatrix(mrd::kGamutRec709, mrd::kGamutAp1, mrd::kAdaptBradford, m);
    const double srgb_ap1[9] = {0.61309740, 0.33952315, 0.04737945, 0.07019372, 0.91635388,
                                0.01345240, 0.02061559, 0.10956977, 0.86981463};
    for (int i = 0; i < 9; ++i) CHECK_NEAR(m[i], srgb_ap1[i], 2e-6);
    mrd::CsGamutMatrix(mrd::kGamutAp0, mrd::kGamutAp1, mrd::kAdaptBradford, m);
    const double ap0_ap1[9] = {1.4514393161, -0.2365107469, -0.2149285693, -0.0765537734, 1.1762296998,
                               -0.0996759264, 0.0083161484, -0.0060324498, 0.9977163014};
    for (int i = 0; i < 9; ++i) CHECK_NEAR(m[i], ap0_ap1[i], 1e-8);
    mrd::CsGamutMatrix(mrd::kGamutRec709, mrd::kGamutXyzD65, mrd::kAdaptBradford, m);
    const double srgb_xyz[9] = {0.4123908, 0.3575843, 0.1804808, 0.2126390, 0.7151687,
                                0.0721923, 0.0193308, 0.1191948, 0.9505322};
    for (int i = 0; i < 9; ++i) CHECK_NEAR(m[i], srgb_xyz[i], 1e-7);
    // White stays white (adapted), and a -> b -> a is the identity.
    bool white = true, round = true;
    for (int g0 = 0; g0 < mrd::kGamutXyzD65; ++g0)
        for (int g1 = 0; g1 < mrd::kGamutXyzD65; ++g1)
            for (int ad = 1; ad <= 2; ++ad) {
                mrd::CsGamutMatrix(g0, g1, ad, m);
                mrd::CsGamutMatrix(g1, g0, ad, n);
                for (int r = 0; r < 3; ++r) {
                    white = white && std::fabs(m[r * 3] + m[r * 3 + 1] + m[r * 3 + 2] - 1.0) < 1e-9;
                    for (int c = 0; c < 3; ++c) {
                        const double p = m[r * 3] * n[c] + m[r * 3 + 1] * n[3 + c] + m[r * 3 + 2] * n[6 + c];
                        round = round && std::fabs(p - (r == c ? 1.0 : 0.0)) < 1e-9;
                    }
                }
            }
    CHECK(white);
    CHECK(round);
    // Bradford and CAT02 differ between whites; no adaptation leaves the white off.
    mrd::CsGamutMatrix(mrd::kGamutRec709, mrd::kGamutAp0, mrd::kAdaptCat02, m);
    mrd::CsGamutMatrix(mrd::kGamutRec709, mrd::kGamutAp0, mrd::kAdaptBradford, n);
    CHECK(std::fabs(m[0] - n[0]) > 1e-5);
    mrd::CsGamutMatrix(mrd::kGamutRec709, mrd::kGamutAp0, mrd::kAdaptNone, m);
    CHECK(std::fabs(m[0] + m[1] + m[2] - 1.0) > 1e-3);
    // The op: sRGB -> linear sRGB is the curve; +1 stop doubles; clamps; Amount 0 copies.
    mrd::ColorOpArgs a;
    a.op = mrd::kOpColorSpace;
    a.i[0] = mrd::kTfSrgb;
    a.i[1] = mrd::kTfLinear;
    a.i[2] = 1;
    mrd::CsGamutMatrix(mrd::kGamutRec709, mrd::kGamutRec709, mrd::kAdaptBradford, m);
    for (int k = 0; k < 9; ++k) a.p[k] = (float)m[k];
    a.p[9] = 1.f;
    a.p[10] = 1.f;
    const F4 in{0.5f, 0.2f, 0.8f, 0.7f};
    F4 o = mrd::ColorOp(a, in, 0.f, 0.f);
    CHECK_NEAR(o.r, mrd::CsDecode(mrd::kTfSrgb, 0.5f), 1e-7);
    CHECK_NEAR(o.b, mrd::CsDecode(mrd::kTfSrgb, 0.8f), 1e-7);
    CHECK(o.a == 0.7f);
    a.p[9] = 2.f;
    o = mrd::ColorOp(a, in, 0.f, 0.f);
    CHECK_NEAR(o.g, 2.f * mrd::CsDecode(mrd::kTfSrgb, 0.2f), 1e-7);
    a.p[9] = 8.f;
    a.i[2] = 3;
    o = mrd::ColorOp(a, in, 0.f, 0.f);
    CHECK(o.r == 1.f && o.b == 1.f);
    a.p[10] = 0.f;
    o = mrd::ColorOp(a, in, 0.f, 0.f);
    CHECK(o.r == in.r && o.g == in.g && o.b == in.b);
    // LogC3 AWG3 -> ACEScg: LogC3 grey lands on 0.18 (the grey stays neutral).
    a.i[0] = mrd::kTfLogC3;
    a.i[1] = mrd::kTfLinear;
    a.i[2] = 1;
    a.p[9] = 1.f;
    a.p[10] = 1.f;
    mrd::CsGamutMatrix(mrd::kGamutAwg3, mrd::kGamutAp1, mrd::kAdaptBradford, m);
    for (int k = 0; k < 9; ++k) a.p[k] = (float)m[k];
    o = mrd::ColorOp(a, F4{0.3910068f, 0.3910068f, 0.3910068f, 1.f}, 0.f, 0.f);
    CHECK_NEAR(o.r, 0.18f, 2e-6);
    CHECK_NEAR(o.g, 0.18f, 2e-6);
    CHECK_NEAR(o.b, 0.18f, 2e-6);
}

void TestLooks() {
    // Every look keeps [0, 1] in [0, 1] and stays monotone along the grey axis.
    bool in_range = true, mono_grey = true;
    for (int lk = 1; lk <= 16; ++lk) {
        float prev = -1.f;
        for (int i = 0; i <= 20; ++i) {
            const float v = (float)i / 20.f;
            float r = v, g = v, b = v;
            mrd::LookApply(lk, &r, &g, &b);
            const float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            in_range = in_range && r >= 0.f && r <= 1.f && g >= 0.f && g <= 1.f && b >= 0.f && b <= 1.f;
            mono_grey = mono_grey && y >= prev - 1e-6f;
            prev = y;
        }
        for (int i = 0; i < 64; ++i) {  // saturated corners and mixtures
            float r = (float)(i & 3) / 3.f, g = (float)((i >> 2) & 3) / 3.f, b = (float)(i >> 4) / 3.f;
            mrd::LookApply(lk, &r, &g, &b);
            in_range = in_range && r >= 0.f && r <= 1.f && g >= 0.f && g <= 1.f && b >= 0.f && b <= 1.f;
        }
    }
    CHECK(in_range);
    CHECK(mono_grey);
    // Each look's character.
    auto look = [](int lk, float r, float g, float b) {
        mrd::LookApply(lk, &r, &g, &b);
        return F4{r, g, b, 1.f};
    };
    F4 o = look(1, 0.2f, 0.2f, 0.2f);  // Teal and Orange: teal shadows ...
    CHECK(o.b > o.r && o.g > o.r);
    o = look(1, 0.8f, 0.8f, 0.8f);  // ... orange highlights
    CHECK(o.r > o.g && o.g > o.b);
    o = look(6, 0.5f, 0.5f, 0.5f);  // Sepia: warm brown ramp
    CHECK(o.r > o.g && o.g > o.b);
    o = look(6, 0.f, 0.f, 0.f);
    CHECK_NEAR(o.r, 0.08f, 0.02);
    o = look(10, 0.9f, 0.1f, 0.3f);  // Mono Contrast: grey
    CHECK(o.r == o.g && o.g == o.b);
    o = look(5, 0.5f, 0.5f, 0.5f);  // Day for Night: dark and blue
    CHECK(o.b > o.r && 0.2126f * o.r + 0.7152f * o.g + 0.0722f * o.b < 0.35f);
    o = look(9, 0.f, 0.f, 0.f);  // Faded: lifted blacks
    CHECK(o.r > 0.05f && o.g > 0.05f && o.b > 0.05f);
    o = look(13, 0.6f, 0.4f, 0.3f);  // Vivid: more saturated
    CHECK(o.r - o.b > 0.3f);
    // The pixel path: no look, Amount 0 or Mix 0 leave the pixel; looks run in order.
    mrd::LookArgs a;
    const F4 in{0.7f, 0.4f, 0.2f, 0.6f};
    o = mrd::LookPixel(a, in);
    CHECK(o.r == in.r && o.g == in.g && o.b == in.b && o.a == in.a);
    a.look[0] = 1;
    a.mix[0] = 0.f;
    o = mrd::LookPixel(a, in);
    CHECK(o.r == in.r && o.g == in.g && o.b == in.b);
    a.mix[0] = 1.f;
    a.amount = 0.f;
    o = mrd::LookPixel(a, in);
    CHECK(o.r == in.r && o.g == in.g && o.b == in.b);
    a.amount = 1.f;
    a.look[1] = 10;  // then Mono Contrast: grey whatever came first
    o = mrd::LookPixel(a, in);
    CHECK(o.r == o.g && o.g == o.b && o.a == in.a);
    // Host space linear sRGB, LUT space sRGB: the look sees the sRGB encoding
    // (same as grading an sRGB pixel, then back to linear).
    mrd::LookArgs c;
    c.host_tf = mrd::kTfLinear;
    c.lut_tf = mrd::kTfSrgb;
    c.convert = 1;
    c.look[0] = 6;
    const F4 lin{mrd::CsDecode(mrd::kTfSrgb, 0.5f), mrd::CsDecode(mrd::kTfSrgb, 0.5f),
                 mrd::CsDecode(mrd::kTfSrgb, 0.5f), 1.f};
    o = mrd::LookPixel(c, lin);
    const F4 e = look(6, 0.5f, 0.5f, 0.5f);
    CHECK_NEAR(o.r, mrd::CsDecode(mrd::kTfSrgb, e.r), 1e-6);
    CHECK_NEAR(o.b, mrd::CsDecode(mrd::kTfSrgb, e.b), 1e-6);
    // A host -> LUT -> host round trip with Mix 0 returns the pixel (LogC3 AWG3 via sRGB).
    mrd::LookArgs d;
    d.host_tf = mrd::kTfLogC3;
    d.lut_tf = mrd::kTfSrgb;
    d.convert = 1;
    double mm[9];
    mrd::CsGamutMatrix(mrd::kGamutAwg3, mrd::kGamutRec709, mrd::kAdaptBradford, mm);
    for (int k = 0; k < 9; ++k) d.to_lut[k] = (float)mm[k];
    mrd::CsGamutMatrix(mrd::kGamutRec709, mrd::kGamutAwg3, mrd::kAdaptBradford, mm);
    for (int k = 0; k < 9; ++k) d.to_host[k] = (float)mm[k];
    d.look[0] = 2;
    d.mix[0] = 0.f;
    o = mrd::LookPixel(d, F4{0.45f, 0.40f, 0.35f, 1.f});
    CHECK_NEAR(o.r, 0.45f, 1e-5);
    CHECK_NEAR(o.g, 0.40f, 1e-5);
    CHECK_NEAR(o.b, 0.35f, 1e-5);
}

void TestNightSky() {
    const double d2r = 3.14159265358979323846 / 180.0;
    // Julian days (Meeus examples 7.a, 7.b) and Greenwich mean sidereal time (12.a, 12.b).
    CHECK_NEAR(mrd::SkyJulianDay(1957, 10, 4.81), 2436116.31, 1e-6);
    CHECK_NEAR(mrd::SkyJulianDay(2000, 1, 1.5), 2451545.0, 1e-9);
    CHECK_NEAR(mrd::SkyJulianDay(1987, 6, 19.5), 2446966.0, 1e-9);
    CHECK_NEAR(mrd::SkyGmstDeg(mrd::SkyJulianDay(1987, 4, 10.0)), 197.693195, 1e-5);
    CHECK_NEAR(mrd::SkyGmstDeg(mrd::SkyJulianDay(1987, 4, 10.0 + (19.0 + 21.0 / 60.0) / 24.0)), 128.7378734, 1e-5);
    // Precession (Meeus 21.b, theta Persei with its proper motion applied): J2000 -> 2028 Nov 13.19.
    double P[9];
    mrd::SkyPrecessionMatrix(2462088.69, P);
    const double a0 = (2.0 + 44.0 / 60.0 + 12.975 / 3600.0) * 15.0 * d2r, d0 = (49.0 + 13.0 / 60.0 + 39.90 / 3600.0) * d2r;
    const double v0[3] = {std::cos(d0) * std::cos(a0), std::cos(d0) * std::sin(a0), std::sin(d0)};
    double v1[3];
    for (int r = 0; r < 3; ++r) v1[r] = P[r * 3] * v0[0] + P[r * 3 + 1] * v0[1] + P[r * 3 + 2] * v0[2];
    CHECK_NEAR(std::atan2(v1[1], v1[0]) / d2r, (2.0 + 46.0 / 60.0 + 11.331 / 3600.0) * 15.0, 3e-4);
    CHECK_NEAR(std::asin(v1[2]) / d2r, 49.0 + 20.0 / 60.0 + 54.54 / 3600.0, 3e-4);
    // Equatorial -> horizontal (Meeus 13.b: Venus from the US Naval Observatory).
    double H[9];
    const double lst = (8.0 + 34.0 / 60.0 + 56.853 / 3600.0) * 15.0 - (77.0 + 3.0 / 60.0 + 56.0 / 3600.0);
    mrd::SkyHorizonMatrix(38.0 + 55.0 / 60.0 + 17.0 / 3600.0, lst, H);
    const double ra = (23.0 + 9.0 / 60.0 + 16.641 / 3600.0) * 15.0 * d2r, de = -(6.0 + 43.0 / 60.0 + 11.61 / 3600.0) * d2r;
    const double ve[3] = {std::cos(de) * std::cos(ra), std::cos(de) * std::sin(ra), std::sin(de)};
    double enu[3];
    for (int r = 0; r < 3; ++r) enu[r] = H[r * 3] * ve[0] + H[r * 3 + 1] * ve[1] + H[r * 3 + 2] * ve[2];
    CHECK_NEAR(std::asin(enu[2]) / d2r, 15.1249, 1e-3);
    CHECK_NEAR(std::atan2(enu[0], enu[1]) / d2r + 360.0, 68.0337 + 180.0, 1e-3);  // Meeus: azimuth from South
    // The catalog: ~5,000 stars; Sirius the brightest; Polaris near the pole.
    const int n = mrd::SkyStarCount();
    CHECK(n > 4500 && n < 5500);
    int sirius = 0, polaris = -1;
    float best = 99.f;
    for (int i = 0; i < n; ++i) {
        float sr, sd, sv;
        mrd::SkyStarCatalog(i, &sr, &sd, &sv);
        if (sv < best) {
            best = sv;
            sirius = i;
        }
        if (sd > 89.f * (float)d2r && sv < 2.2f) polaris = i;
    }
    CHECK_NEAR(best, -1.46f, 0.02);
    CHECK(polaris >= 0);
    // From New York, Polaris stands at about the latitude (0.74 degrees off the pole).
    mrd::SkyArgs a;
    mrd::SkyView v;  // New York, 2026 June 21 22:00 EST
    mrd::SkySetup(v, &a);
    float pr, pd, pv;
    mrd::SkyStarCatalog(polaris, &pr, &pd, &pv);
    const float pvec[3] = {std::cos(pd) * std::cos(pr), std::cos(pd) * std::sin(pr), std::sin(pd)};
    const float palt = std::asin(a.U[0] * pvec[0] + a.U[1] * pvec[1] + a.U[2] * pvec[2]) / (float)d2r;
    CHECK(std::fabs(palt - 40.7128f) < 0.8f);
    // Aim a 10-degree view at Sirius (New York, 2026 Jan 15 23:30 EST): it lands mid-frame.
    mrd::SkyView w;
    w.month = 1;
    w.day = 15.0;
    w.hour = 23.5;
    w.fov = 10.0;
    w.width_px = 65.0;
    w.cx = 32.5;
    w.cy = 32.5;
    w.alt = 0.0;
    w.az = 0.0;
    mrd::SkySetup(w, &a);  // the altitude row U does not depend on the view
    float sr, sd, sv;
    mrd::SkyStarCatalog(sirius, &sr, &sd, &sv);
    const float sv3[3] = {std::cos(sd) * std::cos(sr), std::cos(sd) * std::sin(sr), std::sin(sd)};
    // East / North / Up of Sirius = the camera rows at az 0, alt 0 (right = East, up = Up, forward = North).
    const float east = a.M[0] * sv3[0] + a.M[1] * sv3[1] + a.M[2] * sv3[2];
    const float north = a.M[6] * sv3[0] + a.M[7] * sv3[1] + a.M[8] * sv3[2];
    const float up = a.M[3] * sv3[0] + a.M[4] * sv3[1] + a.M[5] * sv3[2];
    CHECK_NEAR(up, a.U[0] * sv3[0] + a.U[1] * sv3[1] + a.U[2] * sv3[2], 1e-6);
    CHECK(up > 0.3f);  // well up on a January night
    w.az = std::atan2((double)east, (double)north) / d2r;
    w.alt = std::asin((double)up) / d2r;
    a.twinkle = 0.f;
    a.mag_limit = 6.f;
    mrd::SkySetup(w, &a);
    ImageF src(65, 65), out(65, 65);
    mrd::SkyRender(src.cview(), out.view(), a);
    int bx = 0, by = 0;
    float bv = -1.f;
    for (int y = 0; y < 65; ++y)
        for (int x = 0; x < 65; ++x)
            if (out.at(x, y).green > bv) {
                bv = out.at(x, y).green;
                bx = x;
                by = y;
            }
    CHECK(bx == 32 && by == 32);
    CHECK(bv > 1.f);  // Sirius: sqrt of 10^(0.4 x 2.46) ~ 3 x Brightness at its core
    CHECK(out.at(0, 0).alpha == 1.f);  // Sky mode is opaque
    // Over Layer on a transparent layer: only the stars show, the rest stays clear.
    a.mode = 1;
    mrd::SkyRender(src.cview(), out.view(), a);
    CHECK(out.at(32, 32).alpha > 0.9f && out.at(0, 0).alpha == 0.f);
}

void TestHotspotsOp() {
    mrd::ColorOpArgs a;
    a.op = mrd::kOpHotspots;
    a.i[0] = 1;
    a.p[0] = 0.5f;
    a.p[1] = 0.2f;
    a.p[2] = 1.f;
    a.p[3] = 1.f;
    // Hue and saturation survive: the channel ratios stay exactly the same.
    const F4 lamp{0.9f, 0.6f, 0.3f, 0.8f};  // luma ~0.65: inside the knee
    F4 o = mrd::ColorOp(a, lamp, 0.f, 0.f);
    CHECK_NEAR(o.g / o.r, lamp.g / lamp.r, 1e-6);
    CHECK_NEAR(o.b / o.r, lamp.b / lamp.r, 1e-6);
    CHECK(o.a == lamp.a && o.r > 0.f && o.r < lamp.r);
    // Below the threshold: black; above threshold + softness: untouched (Extract).
    o = mrd::ColorOp(a, F4{0.3f, 0.2f, 0.1f, 1.f}, 0.f, 0.f);
    CHECK(o.r == 0.f && o.g == 0.f && o.b == 0.f);
    const F4 hot{1.f, 0.9f, 0.6f, 1.f};
    o = mrd::ColorOp(a, hot, 0.f, 0.f);
    CHECK_NEAR(o.r, hot.r, 1e-6);
    CHECK_NEAR(o.b, hot.b, 1e-6);
    // Stretch Contrast: luma goes to (Y - t) / (1 - t); chromaticity is untouched.
    a.i[0] = 2;
    a.p[1] = 0.f;
    const float yh = 0.2126f * hot.r + 0.7152f * hot.g + 0.0722f * hot.b;
    o = mrd::ColorOp(a, hot, 0.f, 0.f);
    const float yo = 0.2126f * o.r + 0.7152f * o.g + 0.0722f * o.b;
    CHECK_NEAR(yo, (yh - 0.5f) / 0.5f, 1e-5);
    CHECK_NEAR(o.g / o.r, hot.g / hot.r, 1e-6);
    // Boost scales; Amount 0 copies; HDR values stay finite and proportional.
    a.p[2] = 2.f;
    o = mrd::ColorOp(a, hot, 0.f, 0.f);
    CHECK_NEAR(0.2126f * o.r + 0.7152f * o.g + 0.0722f * o.b, 2.f * (yh - 0.5f) / 0.5f, 1e-5);
    a.p[3] = 0.f;
    o = mrd::ColorOp(a, hot, 0.f, 0.f);
    CHECK(o.r == hot.r && o.g == hot.g && o.b == hot.b);
    a.p[3] = 1.f;
    o = mrd::ColorOp(a, F4{6.f, 4.f, 2.f, 1.f}, 0.f, 0.f);
    CHECK(std::isfinite(o.r) && o.r > 0.f);
    CHECK_NEAR(o.g / o.r, 4.f / 6.f, 1e-6);
}

void TestDiffuseOp() {
    // Each pixel takes a source pixel within the area; the source encodes its own x / y.
    const int W = 64, H = 48;
    ImageF src(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) src.at(x, y) = PxF{1.f, (float)x / 255.f, (float)y / 255.f, 0.f};  // alpha, red = x, green = y, blue
    mrd::GatherArgs a;
    a.op = mrd::kGatherDiffuse;
    a.p[0] = 6.f;
    a.p[1] = 3.f;
    a.i[0] = 1;
    a.salt = 77u;
    a.edge = mrd::WarpEdge::Hold;
    mrd::GatherRender(src.cview(), out.view(), a);
    bool in_box = true, moved = false;
    double sx = 0.0, sy = 0.0;
    for (int y = 8; y < H - 8; ++y)
        for (int x = 8; x < W - 8; ++x) {
            const int dx = (int)std::lround(out.at(x, y).red * 255.f) - x;
            const int dy = (int)std::lround(out.at(x, y).green * 255.f) - y;
            in_box = in_box && std::abs(dx) <= 6 && std::abs(dy) <= 3;
            moved = moved || dx != 0 || dy != 0;
            sx += dx;
            sy += dy;
        }
    CHECK(in_box);
    CHECK(moved);
    const double n = (W - 16) * (H - 16);
    CHECK(std::fabs(sx / n) < 0.3 && std::fabs(sy / n) < 0.3);  // unbiased
    // A disc: the offsets stay inside the ellipse (+ half a pixel of rounding).
    a.i[0] = 2;
    mrd::GatherRender(src.cview(), out.view(), a);
    bool in_disc = true;
    for (int y = 8; y < H - 8; ++y)
        for (int x = 8; x < W - 8; ++x) {
            const double dx = std::lround(out.at(x, y).red * 255.f) - x, dy = std::lround(out.at(x, y).green * 255.f) - y;
            in_disc = in_disc && (dx * dx) / (6.5 * 6.5) + (dy * dy) / (3.5 * 3.5) <= 1.0001;
        }
    CHECK(in_disc);
    // Amount 0 copies; the same salt repeats exactly; another salt scrambles differently.
    a.p[0] = a.p[1] = 0.f;
    mrd::GatherRender(src.cview(), out.view(), a);
    bool same = true;
    for (int i = 0; i < W * H; ++i) same = same && out.px[i].red == src.px[i].red && out.px[i].green == src.px[i].green;
    CHECK(same);
    a.p[0] = 6.f;
    a.p[1] = 3.f;
    ImageF o2(W, H), o3(W, H);
    mrd::GatherRender(src.cview(), o2.view(), a);
    mrd::GatherRender(src.cview(), out.view(), a);
    a.salt = 78u;
    mrd::GatherRender(src.cview(), o3.view(), a);
    bool rep = true, diff = false;
    for (int i = 0; i < W * H; ++i) {
        rep = rep && o2.px[i].red == out.px[i].red;
        diff = diff || o2.px[i].red != o3.px[i].red;
    }
    CHECK(rep);
    CHECK(diff);
}

void TestTimeHoldEvery() {
    // Freeze Frame, Every N Frames: 5 -> frames 0..4 hold 0, 5..9 hold 5 (the catalog's 1 1 1 1 1 6 6 6 6 6 11).
    CHECK(mrd::TimeHoldEvery(0, 5) == 0 && mrd::TimeHoldEvery(4, 5) == 0);
    CHECK(mrd::TimeHoldEvery(5, 5) == 5 && mrd::TimeHoldEvery(9, 5) == 5 && mrd::TimeHoldEvery(10, 5) == 10);
    CHECK(mrd::TimeHoldEvery(7, 1) == 7 && mrd::TimeHoldEvery(7, 0) == 7);  // n < 1 -> every frame
    CHECK(mrd::TimeHoldEvery(-1, 5) == -5 && mrd::TimeHoldEvery(-5, 5) == -5 && mrd::TimeHoldEvery(-6, 5) == -10);
}

void TestZComp() {
    // A red, B blue (opaque); A's depth 0.3 everywhere; B's 0.1 on the left
    // (B nearer), 0.6 on the right (A nearer).
    const int W = 8, H = 2;
    ImageF A(W, H), B(W, H), DA(W, H), DB(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            A.at(x, y) = PxF{1.f, 1.f, 0.f, 0.f};
            B.at(x, y) = PxF{1.f, 0.f, 0.f, 1.f};
            DA.at(x, y) = PxF{1.f, 0.3f, 0.3f, 0.3f};
            const float d = x < W / 2 ? 0.1f : 0.6f;
            DB.at(x, y) = PxF{1.f, d, d, d};
        }
    mrd::ZCompArgs a;
    mrd::ZCompRender(A.cview(), B.cview(), DA.cview(), DB.cview(), out.view(), a);
    CHECK(out.at(1, 0).blue == 1.f && out.at(1, 0).red == 0.f);  // B in front
    CHECK(out.at(6, 0).red == 1.f && out.at(6, 0).blue == 0.f);  // A in front
    // Offset A pushes A behind B everywhere.
    a.offset = 0.5f;
    mrd::ZCompRender(A.cview(), B.cview(), DA.cview(), DB.cview(), out.view(), a);
    CHECK(out.at(6, 0).blue == 1.f);
    // Softness blends the two orders where the depths are close: dB - dA' = 0 -> half.
    a.offset = 0.3f;
    a.soft = 0.1f;
    mrd::ZCompRender(A.cview(), B.cview(), DA.cview(), DB.cview(), out.view(), a);
    CHECK_NEAR(out.at(6, 0).red, 0.5f, 1e-6);
    CHECK_NEAR(out.at(6, 0).alpha, 1.f, 1e-6);
    CHECK_NEAR(mrd::ZCompFront(0.3f, 0.6f, a), 0.5f, 1e-6);
    // An absent depth map is far: A (0.3) in front of a B without depth.
    a = mrd::ZCompArgs{};
    mrd::ZCompRender(A.cview(), B.cview(), DA.cview(), mrd::ConstView<PxF>{}, out.view(), a);
    CHECK(out.at(1, 0).red == 1.f);
    // White Is Near inverts: B's 0.1 is now far on the left.
    a.invert = 1;
    mrd::ZCompRender(A.cview(), B.cview(), DA.cview(), DB.cview(), out.view(), a);
    CHECK(out.at(1, 0).red == 1.f && out.at(6, 0).blue == 1.f);
    // A transparent front shows what is behind it; the matte view.
    a = mrd::ZCompArgs{};
    A.at(6, 0) = PxF{0.f, 1.f, 0.f, 0.f};
    mrd::ZCompRender(A.cview(), B.cview(), DA.cview(), DB.cview(), out.view(), a);
    CHECK(out.at(6, 0).blue == 1.f);
    a.show = 2;
    mrd::ZCompRender(A.cview(), B.cview(), DA.cview(), DB.cview(), out.view(), a);
    CHECK(out.at(6, 1).green == 1.f && out.at(1, 1).green == 0.f);
}

void TestHotspot() {
    // A bright disc (radius 3) at pixel (30, 20) on a dark layer: the spot
    // lands on its center; the view's placement (cx0) does not matter.
    const int W = 64, H = 48;
    ImageF img(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float dx = (float)x - 30.f, dy = (float)y - 20.f;
            const float v = dx * dx + dy * dy <= 9.f ? 1.f : 0.1f;
            img.at(x, y) = PxF{1.f, v, v, v};
        }
    mrd::HotspotArgs h;
    h.lw = W;
    h.lh = H;
    h.gx = 32;
    h.gy = 24;
    h.box = 1;
    float x = 0.f, y = 0.f, l = 0.f;
    mrd::FindHotspot(img.cview(), h, &x, &y, &l);
    CHECK(std::fabs(x - 30.5f) < 1.f && std::fabs(y - 20.5f) < 1.f);
    CHECK(l > 0.9f);
    ImageF part(40, 30);  // the layer's (20, 10).. as the view: same answer
    for (int yy = 0; yy < 30; ++yy)
        for (int xx = 0; xx < 40; ++xx) part.at(xx, yy) = img.at(xx + 20, yy + 10);
    mrd::HotspotArgs hp = h;
    hp.cx0 = 20;
    hp.cy0 = 10;
    float x2 = 0.f, y2 = 0.f, l2 = 0.f;
    mrd::FindHotspot(part.cview(), hp, &x2, &y2, &l2);
    CHECK(std::fabs(x2 - x) < 1e-5f && std::fabs(y2 - y) < 1e-5f && l2 == l);
    // No light: the layer center, Lmax 0.
    ImageF dark(W, H);
    for (int i = 0; i < W * H; ++i) dark.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
    mrd::FindHotspot(dark.cview(), h, &x, &y, &l);
    CHECK(x == 32.f && y == 24.f && l == 0.f);
    // Two equal spots far apart: the first in scan order wins outright.
    for (int yy = 0; yy < H; ++yy)
        for (int xx = 0; xx < W; ++xx) {
            const bool on = (std::abs(xx - 10) <= 1 && std::abs(yy - 10) <= 1) ||
                            (std::abs(xx - 50) <= 1 && std::abs(yy - 10) <= 1);
            dark.at(xx, yy) = on ? PxF{1.f, 1.f, 1.f, 1.f} : PxF{1.f, 0.f, 0.f, 0.f};
        }
    mrd::FindHotspot(dark.cview(), h, &x, &y, &l);
    CHECK(std::fabs(x - 10.5f) < 1.5f && std::fabs(y - 10.5f) < 1.5f);
    // The fade below Min Brightness.
    CHECK(mrd::HotspotFade(0.5f, 0.6f) == 0.f);
    CHECK(mrd::HotspotFade(0.8f, 0.6f) == 1.f);
    CHECK(mrd::HotspotFade(0.f, 0.f) == 1.f);
    CHECK_NEAR(mrd::HotspotFade(0.65f, 0.6f), 0.5f, 1e-5);
    // Several spots: the two equal ones both, brightest-first order kept by
    // scan order; a dark layer has only spot 0 (the center).
    float xs[4], ys[4], ls[4];
    const int n2 = mrd::FindHotspots(dark.cview(), h, 2, 2, xs, ys, ls);
    CHECK(n2 == 2);
    CHECK(std::fabs(xs[0] - 10.5f) < 1.5f && std::fabs(xs[1] - 50.5f) < 1.5f && std::fabs(ys[1] - 10.5f) < 1.5f);
    CHECK(ls[0] == ls[1]);
    float x1 = 0.f, y1 = 0.f, l1 = 0.f;
    mrd::FindHotspot(dark.cview(), h, &x1, &y1, &l1);
    CHECK(x1 == xs[0] && y1 == ys[0] && l1 == ls[0]);
    ImageF black(W, H);
    for (int i = 0; i < W * H; ++i) black.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
    CHECK(mrd::FindHotspots(black.cview(), h, 3, 2, xs, ys, ls) == 1 && xs[0] == 32.f && ls[0] == 0.f);
    // No flares: the layer comes back (opaque: exactly).
    ImageF fo(W, H);
    mrd::GatherArgs fl;
    fl.op = 15;
    mrd::TrackedFlaresRender(img.cview(), fo.view(), fl, 0, xs, ys, ls, 0.f, 0.f, false);
    bool same = true;
    for (int i = 0; i < W * H; ++i) same = same && fo.px[i].red == img.px[i].red;
    CHECK(same);
}

void TestZapFan() {
    // An opaque disc (radius 20) centered in a transparent 80 x 60 object layer.
    const int W = 80, H = 60;
    ImageF obj(W, H), bg(W, H), out(W, H), part(30, 25);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float dx = (float)x + 0.5f - 40.f, dy = (float)y + 0.5f - 30.f;
            obj.at(x, y) = dx * dx + dy * dy < 400.f ? PxF{1.f, 1.f, 1.f, 1.f} : PxF{0.f, 0.f, 0.f, 0.f};
            bg.at(x, y) = PxF{1.f, 0.1f, 0.1f, 0.2f};
        }
    mrd::ZapFanArgs a;
    a.lw = W;
    a.lh = H;
    a.blur = 1;
    a.thr = 0.3f;
    // A clean step reads 1 across the disjoint windows (h = blur + 1).
    float dx = 0.f, dy = 0.f;
    mrd::ZapFanEdge(obj.cview(), a, 0, 0, 20, 30, &dx, &dy);
    CHECK_NEAR(dx, 1.f, 1e-6);
    CHECK_NEAR(dy, 0.f, 1e-6);
    // Every bolt's edge point lies on the rim with an outward normal; bolts differ.
    bool rim = true, outward = true, differ = false;
    float x0 = 0.f, y0 = 0.f;
    for (int k = 0; k < 8; ++k) {
        float x = 0.f, y = 0.f, nx = 0.f, ny = 0.f;
        mrd::ZapFanPoint(obj.cview(), a, 0, 0, k, &x, &y, &nx, &ny);
        const float rx = x - 40.f, ry = y - 30.f, r = std::sqrt(rx * rx + ry * ry);
        rim = rim && std::fabs(r - 20.f) <= 3.f;
        outward = outward && (rx * nx + ry * ny) / r > 0.8f;
        if (k == 0) {
            x0 = x;
            y0 = y;
        } else if (x != x0 || y != y0) {
            differ = true;
        }
    }
    CHECK(rim);
    CHECK(outward);
    CHECK(differ);
    // Nothing qualifies (threshold above any step, or no object): bolts off, the layer untouched.
    float x = 0.f, y = 0.f, nx = 0.f, ny = 0.f;
    mrd::ZapFanArgs hi = a;
    hi.thr = 2.f;
    mrd::ZapFanPoint(obj.cview(), hi, 0, 0, 0, &x, &y, &nx, &ny);
    CHECK(x >= 1e28f);
    mrd::ZapFanRender(bg.cview(), mrd::ConstView<PxF>{}, out.view(), a);
    bool same = true;
    for (int i = 0; i < W * H; ++i) same = same && out.px[i].red == bg.px[i].red && out.px[i].blue == bg.px[i].blue;
    CHECK(same);
    // Zap From lights the outside of the rim; a ROI-shifted window matches.
    a.mode = 2;
    a.len = 15.f;
    mrd::ZapFanRender(bg.cview(), obj.cview(), out.view(), a);
    float lit = 0.f;
    for (int i = 0; i < W * H; ++i) lit = std::max(lit, out.px[i].blue);
    CHECK(lit > 0.5f);
    mrd::ZapFanArgs b = a;
    b.layer_x0 = 40.f;
    b.layer_y0 = 30.f;
    b.origin_x = b.origin2_x = 40;
    b.origin_y = b.origin2_y = 30;
    mrd::ZapFanRender(bg.cview(), obj.cview(), part.view(), b);
    same = true;
    for (int yy = 0; yy < 25; ++yy)
        for (int xx = 0; xx < 30; ++xx) same = same && part.at(xx, yy).blue == out.at(xx + 40, yy + 30).blue;
    CHECK(same);
}

void TestFreeLens() {
    mrd::LensElement e;
    e.kind = mrd::kLeGlow;
    CHECK_NEAR(mrd::LensShape(e, 0.f, 0.f, 10.f), 1.f, 1e-6);
    e.kind = mrd::kLeDisc;
    e.soft = 0.2f;
    CHECK(mrd::LensShape(e, 5.f, 0.f, 10.f) == 1.f && mrd::LensShape(e, 10.5f, 0.f, 10.f) == 0.f);
    e.kind = mrd::kLeRing;
    CHECK_NEAR(mrd::LensShape(e, 0.f, 10.f, 10.f), 1.f, 1e-6);  // peak on the rim
    CHECK(mrd::LensShape(e, 0.f, 5.f, 10.f) == 0.f);
    e.kind = mrd::kLePolygon;  // hexagon: an edge midpoint at the apothem is on the edge; a corner beyond it is out
    e.sides = 6;
    e.soft = 0.f;
    const float ap = 10.f * std::cos(3.14159265f / 6.f);
    const float th = 0.5f * 6.28318530717958647692f / 6.f;
    CHECK(mrd::LensShape(e, 0.9f * ap * std::cos(th), 0.9f * ap * std::sin(th), 10.f) == 1.f);
    CHECK(mrd::LensShape(e, 1.05f * ap * std::cos(th), 1.05f * ap * std::sin(th), 10.f) == 0.f);
    e.kind = mrd::kLeStreak;  // long along its rotation, thin across
    e.rot = 0.f;
    CHECK(mrd::LensShape(e, 5.f, 0.f, 10.f) > 0.5f && mrd::LensShape(e, 0.f, 5.f, 10.f) < 1e-6f);
    e.kind = mrd::kLeStar;  // rays along 0 and 60 degrees, dark between
    e.sides = 6;
    e.soft = 0.5f;
    CHECK(mrd::LensShape(e, 3.f, 0.f, 10.f) > 10.f * mrd::LensShape(e, 3.f * std::cos(0.5236f), 3.f * std::sin(0.5236f), 10.f));
    // All off: the layer untouched. Dispersion: blue reaches past red at a disc's rim.
    const int W = 20, H = 10;
    ImageF src(W, H), out(W, H);
    for (int i = 0; i < W * H; ++i) src.px[i] = PxF{1.f, 0.2f, 0.3f, 0.4f};
    mrd::FreeLensArgs a;
    for (int k = 0; k < mrd::kLensMaxElements; ++k) a.e[k].kind = mrd::kLeOff;
    mrd::FreeLensRender(src.cview(), out.view(), a);
    bool same = true;
    for (int i = 0; i < W * H; ++i) same = same && out.px[i].green == src.px[i].green;
    CHECK(same);
    a.lx = 5.f;
    a.ly = 5.f;
    a.e[0].kind = mrd::kLeDisc;
    a.e[0].size = 6.f;
    a.e[0].soft = 0.1f;
    a.e[0].disp = 0.3f;
    for (int i = 0; i < W * H; ++i) src.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
    mrd::FreeLensRender(src.cview(), out.view(), a);
    CHECK(out.at(11, 5).blue > 0.5f && out.at(11, 5).red == 0.f);  // 6.5 px out: past red's 4.2, inside blue's 7.8
    // Position 1 puts an element on the pivot.
    a.e[0].disp = 0.f;
    a.e[0].pos = 1.f;
    a.px = 15.f;
    a.py = 5.f;
    mrd::FreeLensRender(src.cview(), out.view(), a);
    CHECK(out.at(15, 5).green == 1.f && out.at(4, 5).green == 0.f);
}

void TestInfill() {
    // Left half red, right half blue (opaque); the matte marks a 4-px column
    // in the middle as a hole.
    const int W = 32, H = 16;
    ImageF src(W, H), matte(W, H), out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            src.at(x, y) = x < W / 2 ? PxF{1.f, 1.f, 0.f, 0.f} : PxF{1.f, 0.f, 0.f, 1.f};
            const float m = x >= 14 && x < 18 ? 1.f : 0.f;
            matte.at(x, y) = PxF{1.f, m, m, m};
        }
    mrd::InfillArgs a;
    a.lw = W;
    a.lh = H;
    a.soft = 0.f;
    int lw[mrd::kInfillMaxLevels], lh[mrd::kInfillMaxLevels];
    CHECK(mrd::InfillLevels(W, H, lw, lh) == 6 && lw[5] == 1 && lh[5] == 1);
    CHECK(mrd::InfillLevels(1, 1, lw, lh) == 2);
    // No matte: the layer comes back exactly.
    mrd::InfillRender(src.cview(), mrd::ConstView<PxF>{}, out.view(), a);
    bool same = true;
    for (int i = 0; i < W * H; ++i) same = same && out.px[i].red == src.px[i].red && out.px[i].blue == src.px[i].blue;
    CHECK(same);
    // With the matte: kept pixels exact, the hole a blend of both sides (red
    // fading toward the blue side), opaque.
    mrd::InfillRender(src.cview(), matte.cview(), out.view(), a);
    CHECK(out.at(5, 8).red == 1.f && out.at(25, 8).blue == 1.f);
    CHECK(out.at(14, 8).red > out.at(17, 8).red);
    CHECK(out.at(15, 8).red > 0.2f && out.at(15, 8).red < 0.9f);
    CHECK_NEAR(out.at(15, 8).red + out.at(15, 8).blue, 1.f, 1e-5);
    CHECK_NEAR(out.at(15, 8).alpha, 1.f, 1e-5);
    // A hole in a uniform field takes that color.
    ImageF flat(W, H);
    for (int i = 0; i < W * H; ++i) flat.px[i] = PxF{1.f, 0.3f, 0.6f, 0.2f};
    mrd::InfillRender(flat.cview(), matte.cview(), out.view(), a);
    CHECK_NEAR(out.at(16, 4).green, 0.6f, 1e-5);
    // Transparent Areas: a transparent hole becomes opaque, kept pixels exact.
    ImageF holey = src;
    for (int y = 6; y < 10; ++y)
        for (int x = 10; x < 22; ++x) holey.at(x, y) = PxF{0.f, 0.f, 0.f, 0.f};
    mrd::InfillArgs t = a;
    t.fill_alpha = 1;
    mrd::InfillRender(holey.cview(), mrd::ConstView<PxF>{}, out.view(), t);
    CHECK_NEAR(out.at(12, 8).alpha, 1.f, 1e-5);
    CHECK(out.at(12, 8).red > 0.5f);
    CHECK(out.at(3, 2).red == 1.f && out.at(3, 2).alpha == 1.f);
    // A window renders what the full frame does.
    mrd::InfillRender(src.cview(), matte.cview(), out.view(), a);
    ImageF part(12, 6);
    mrd::InfillArgs p = a;
    p.layer_x0 = 11.f;
    p.layer_y0 = 5.f;
    p.origin_x = p.origin2_x = 11;
    p.origin_y = p.origin2_y = 5;
    mrd::InfillRender(src.cview(), matte.cview(), part.view(), p);
    same = true;
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 12; ++x) same = same && part.at(x, y).red == out.at(x + 11, y + 5).red;
    CHECK(same);
}

void TestCellAvg() {
    // 4-px cells at full res (ds 1): a cell of a checker averages to gray; a
    // uniform cell keeps its color; ROI windows match the full frame.
    const int W = 16, H = 8;
    ImageF src(W, H), out(W, H), part(6, 5);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = x < 8 ? ((x + y) % 2 == 0 ? 1.f : 0.f) : 0.25f;
            src.at(x, y) = PxF{1.f, v, v, v};
        }
    mrd::CellAvgArgs a;
    a.cell = 4.f;
    mrd::CellAvgRender(src.cview(), out.view(), a);
    CHECK_NEAR(out.at(1, 1).red, 0.5f, 1e-6);
    CHECK(out.at(0, 0).red == out.at(3, 3).red);  // one cell, one color
    CHECK_NEAR(out.at(12, 5).green, 0.25f, 1e-6);
    CHECK(out.at(12, 5).alpha == 1.f);
    mrd::CellAvgArgs b = a;
    b.layer_x0 = 5.f;
    b.layer_y0 = 2.f;
    b.origin_x = 5;
    b.origin_y = 2;
    mrd::CellAvgRender(src.cview(), part.view(), b);
    bool same = true;
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 6; ++x) same = same && part.at(x, y).red == out.at(x + 5, y + 2).red;
    CHECK(same);
    // A cell half off the layer (a transparent half) keeps its color, alpha 0.5.
    ImageF half(2, 4), o2(2, 4);
    for (int i = 0; i < 8; ++i) half.px[i] = PxF{1.f, 0.8f, 0.4f, 0.2f};
    mrd::CellAvgRender(half.cview(), o2.view(), a);
    CHECK_NEAR(o2.at(0, 0).alpha, 0.5f, 1e-6);
    CHECK_NEAR(o2.at(1, 3).red, 0.8f, 1e-6);
    // Half resolution: cells of 4 full-res px are 2 render px.
    mrd::CellAvgArgs h = a;
    h.inv_dsx = h.inv_dsy = 2.f;
    mrd::CellAvgRender(src.cview(), out.view(), h);
    CHECK(out.at(0, 0).red == out.at(1, 1).red && out.at(2, 0).red == out.at(3, 1).red);
}

// ---------------------------------------------------------------------------
// Multi-stop gradients (INF-10 arbitrary-data param + MRD Gradient Stops):
// the stop-set model, the flat / text codecs, interpolation and the engine.

namespace {

using mrd::GradStop;
using mrd::GradStops;

GradStops GS(std::initializer_list<float> flat) {
    std::vector<float> v(flat);
    return mrd::GradFromList(v.data(), (int)(v.size() / 5));
}

bool GradValid(const GradStops& g) {
    if (g.n < 1 || g.n > mrd::kMaxGradStops) return false;
    for (int i = 0; i < mrd::kMaxGradStops; ++i) {
        const float v[5] = {g.s[i].pos, g.s[i].r, g.s[i].g, g.s[i].b, g.s[i].a};
        for (float x : v)
            if (!(x >= 0.f && x <= 1.f)) return false;  // also rejects NaN
    }
    for (int i = 1; i < g.n; ++i)
        if (g.s[i].pos < g.s[i - 1].pos) return false;
    for (int i = g.n; i < mrd::kMaxGradStops; ++i)  // the tail repeats the last stop
        if (g.s[i].pos != g.s[g.n - 1].pos || g.s[i].r != g.s[g.n - 1].r || g.s[i].a != g.s[g.n - 1].a) return false;
    return true;
}

// A reference CRC-32 and writer, independent of mrd_core's, to craft files the
// writer itself would never produce (other versions, widened headers / records).
uint32_t RefCrc(const uint8_t* a, size_t na, const uint8_t* b, size_t nb) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < na + nb; ++i) {
        c ^= i < na ? a[i] : b[i - na];
        for (int k = 0; k < 8; ++k) c = (c & 1u) ? (c >> 1) ^ 0xEDB88320u : (c >> 1);
    }
    return ~c;
}

// A header of `hdr` bytes (the bytes past the 16 standard ones are filler),
// then the records; the CRC covers header bytes 0..11 + the records.
std::vector<uint8_t> Craft(unsigned version, unsigned hdr, unsigned count, unsigned stride,
                           const std::vector<uint8_t>& records) {
    std::vector<uint8_t> b(hdr, 0x55);
    b[0] = 'M';
    b[1] = 'G';
    b[2] = 'S';
    b[3] = 'T';
    b[4] = (uint8_t)(version & 255);
    b[5] = (uint8_t)(version >> 8);
    b[6] = (uint8_t)(hdr & 255);
    b[7] = (uint8_t)(hdr >> 8);
    b[8] = (uint8_t)(count & 255);
    b[9] = (uint8_t)(count >> 8);
    b[10] = (uint8_t)(stride & 255);
    b[11] = (uint8_t)(stride >> 8);
    const uint32_t crc = RefCrc(b.data(), 12, records.data(), records.size());
    for (int i = 0; i < 4; ++i) b[12 + i] = (uint8_t)(crc >> (8 * i));
    b.insert(b.end(), records.begin(), records.end());
    return b;
}

void PutF(std::vector<uint8_t>& v, float f) {
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    for (int i = 0; i < 4; ++i) v.push_back((uint8_t)(bits >> (8 * i)));
}

GradStops RandomStops(std::mt19937& rng, int n) {
    std::uniform_real_distribution<float> u(0.f, 1.f);
    GradStops g;
    g.n = n;
    for (int i = 0; i < n; ++i) g.s[i] = GradStop{u(rng), u(rng), u(rng), u(rng), u(rng)};
    mrd::GradNormalize(g);
    return g;
}

}  // namespace

void TestGradStops() {
    // ---- model: default, normalize (sort, clamp, limits, tail)
    const GradStops def = mrd::GradDefault();
    CHECK(def.n == 2 && def.s[0].pos == 0.f && def.s[1].pos == 1.f && def.s[0].r == 0.f && def.s[1].g == 1.f);
    CHECK(GradValid(def));
    {
        GradStops g;
        g.n = 4;
        g.s[0] = GradStop{0.9f, 1.f, 0.f, 0.f, 1.f};
        g.s[1] = GradStop{-3.f, 0.f, 2.f, 0.f, 1.f};                      // below 0 -> 0, green over 1 -> 1
        g.s[2] = GradStop{0.9f, 0.f, 0.f, 1.f, 1.f};                      // equal position keeps its order
        g.s[3] = GradStop{std::nanf(""), std::nanf(""), 0.f, 0.f, 0.5f};  // NaN -> 0
        mrd::GradNormalize(g);
        CHECK(GradValid(g) && g.n == 4);
        CHECK(g.s[0].pos == 0.f && g.s[1].pos == 0.f);  // the clamped one and the NaN one
        CHECK(g.s[0].g == 1.f && g.s[1].r == 0.f);      // stable between equal positions
        CHECK(g.s[2].pos == 0.9f && g.s[2].r == 1.f && g.s[3].b == 1.f);
        GradStops z;
        z.n = 0;
        mrd::GradNormalize(z);
        CHECK(mrd::GradEqual(z, def));
        GradStops many;
        many.n = 40;
        for (int i = 0; i < 16; ++i) many.s[i] = GradStop{i / 15.f, 0.5f, 0.5f, 0.5f, 1.f};
        mrd::GradNormalize(many);
        CHECK(many.n == 16 && GradValid(many));
        CHECK(mrd::GradEqual(mrd::GradFromList(nullptr, 3), def) && mrd::GradEqual(mrd::GradFromList(nullptr, 0), def));
    }

    // ---- editor operations: add (colour from the curve), limit, remove, move
    {
        GradStops g = GS({0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f});
        const int at = mrd::GradAddStop(g, 0.25f);
        CHECK(at == 1 && g.n == 3 && GradValid(g));
        CHECK_NEAR(g.s[1].r, 0.25f, 1e-6);  // sampled from the existing curve
        int added = 0;
        for (int i = 0; i < 40; ++i)
            if (mrd::GradAddStop(g, (float)(i % 13) / 13.f) >= 0) ++added;
        CHECK(g.n == mrd::kMaxGradStops && added == 13 && GradValid(g));  // 3 + 13 = 16, then refused
        CHECK(mrd::GradAddStop(g, 0.5f) == -1);
        for (int i = 0; i < 30; ++i) mrd::GradRemoveStop(g, 1);
        CHECK(g.n == mrd::kMinGradStops && GradValid(g));  // never below two
        CHECK(!mrd::GradRemoveStop(g, 0) && !mrd::GradRemoveStop(g, 7) && g.n == 2);
        // Moving past a neighbour re-sorts and keeps the stop's own colour.
        GradStops m = GS({0.f, 1.f, 0.f, 0.f, 1.f, 0.5f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f});
        const int to = mrd::GradMoveStop(m, 0, 0.8f);
        CHECK(to == 1 && m.s[1].r == 1.f && m.s[1].pos == 0.8f && m.s[0].g == 1.f && GradValid(m));
        CHECK(mrd::GradMoveStop(m, 1, -5.f) == 0 && m.s[0].pos == 0.f && m.s[0].r == 1.f);  // clamped, back to the front
        CHECK(mrd::GradMoveStop(m, 9, 0.5f) == -1);
        mrd::GradSetColor(m, 2, 0.1f, 0.2f, 0.3f, 2.f);
        CHECK(m.s[2].r == 0.1f && m.s[2].a == 1.f);  // alpha clamps
        // A stop added in a transparent area takes the neighbours' colour, not black.
        GradStops clear = GS({0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f, 0.f});
        mrd::GradAddStop(clear, 0.5f);
        CHECK_NEAR(clear.s[1].r, 0.5f, 1e-6);
        CHECK_NEAR(clear.s[1].g, 0.5f, 1e-6);
        CHECK_NEAR(clear.s[1].a, 0.f, 1e-6);
    }

    // ---- gradient evaluation
    {
        const GradStops bw = def;
        CHECK_NEAR(mrd::GradSample(bw, 0.25f, false).g, 0.25f, 1e-6);
        CHECK_NEAR(mrd::GradSample(bw, 0.25f, true).g, 0.15625f, 1e-6);  // smoothstep(0.25)
        CHECK(mrd::GradSample(bw, -1.f, false).r == 0.f && mrd::GradSample(bw, 7.f, false).r == 1.f);
        // Equal positions make a hard edge; the later stop wins at the seam.
        const GradStops hard = GS({0.f, 1.f, 0.f, 0.f, 1.f, 0.5f, 1.f, 0.f, 0.f, 1.f,
                                   0.5f, 0.f, 0.f, 1.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f});
        CHECK(mrd::GradSample(hard, 0.49f, false).r == 1.f && mrd::GradSample(hard, 0.49f, false).b == 0.f);
        CHECK(mrd::GradSample(hard, 0.5f, false).b == 1.f && mrd::GradSample(hard, 0.51f, false).b == 1.f);
        // Premultiplied blending: red fading to transparent stays red (not darker).
        const GradStops fade = GS({0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 0.f, 0.f});
        const F4 mid = mrd::GradSample(fade, 0.5f, false);
        CHECK_NEAR(mid.a, 0.5f, 1e-6);
        CHECK_NEAR(mid.r, 1.f, 1e-6);
        float pm[4];
        mrd::GradPremul(fade, 0.5f, false, pm);
        CHECK_NEAR(pm[0], 0.5f, 1e-6);
        // One stop: a flat colour.
        GradStops one;
        one.n = 1;
        one.s[0] = GradStop{0.3f, 0.2f, 0.4f, 0.6f, 1.f};
        mrd::GradNormalize(one);
        CHECK(mrd::GradSample(one, 0.f, false).g == 0.4f && mrd::GradSample(one, 1.f, true).b == 0.6f);
    }

    // ---- flat codec: golden bytes (made independently of this implementation), round trip, size
    {
        const uint8_t golden[56] = {0x4D, 0x47, 0x53, 0x54, 0x01, 0x00, 0x10, 0x00, 0x02, 0x00, 0x14, 0x00, 0x22, 0x92,
                                    0x4F, 0x4A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00,
                                    0x80, 0x3F, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x80, 0x3F};
        uint8_t buf[mrd::kGradFlatMaxBytes];
        CHECK(mrd::GradFlatSize(def) == 56);
        CHECK(mrd::GradFlatten(def, buf, sizeof buf) == 56);
        CHECK(std::memcmp(buf, golden, 56) == 0);  // little-endian fields, CRC, layout
        GradStops back;
        CHECK(mrd::GradUnflatten(golden, 56, &back) == mrd::kGradDecodeOk && mrd::GradEqual(back, def));
        const uint8_t golden1[36] = {0x4D, 0x47, 0x53, 0x54, 0x01, 0x00, 0x10, 0x00, 0x01, 0x00, 0x14, 0x00,
                                     0x17, 0x5E, 0x7A, 0xBE, 0x00, 0x00, 0x80, 0x3E, 0x00, 0x00, 0x80, 0x3F,
                                     0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x80, 0x3E, 0x00, 0x00, 0x40, 0x3F};
        CHECK(mrd::GradUnflatten(golden1, 36, &back) == mrd::kGradDecodeOk && back.n == 1 && back.s[0].pos == 0.25f &&
              back.s[0].g == 0.5f && back.s[0].a == 0.75f);
        CHECK(mrd::GradFlatten(def, buf, 55) == 0 && mrd::GradFlatten(def, nullptr, 100) == 0);  // too small
        std::mt19937 rng(1234);
        bool all = true;
        for (int it = 0; it < 300; ++it) {
            const GradStops g = RandomStops(rng, 1 + it % 16);
            const size_t sz = mrd::GradFlatten(g, buf, sizeof buf);
            GradStops r;
            const int st = mrd::GradUnflatten(buf, sz, &r);
            all = all && sz == mrd::GradFlatSize(g) && st == mrd::kGradDecodeOk && mrd::GradEqual(r, g) &&
                  std::memcmp(&r.s[0], &g.s[0], sizeof(GradStop) * (size_t)g.n) == 0;
        }
        CHECK(all);
        // Trailing bytes after the stops (a padded buffer) are ignored.
        std::vector<uint8_t> padded(golden, golden + 56);
        padded.resize(90, 0xAB);
        CHECK(mrd::GradUnflatten(padded.data(), padded.size(), &back) == mrd::kGradDecodeOk && mrd::GradEqual(back, def));
    }

    // ---- flat codec: truncated, corrupt, other versions, garbage — never a crash, always a valid set
    {
        std::mt19937 rng(77);
        const GradStops g = RandomStops(rng, 7);
        uint8_t buf[mrd::kGradFlatMaxBytes];
        const size_t sz = mrd::GradFlatten(g, buf, sizeof buf);
        GradStops r;
        bool trunc_ok = true;
        for (size_t len = 0; len < sz; ++len) {
            const int st = mrd::GradUnflatten(buf, len, &r);
            trunc_ok = trunc_ok && !mrd::GradDecodeUsable(st) && mrd::GradEqual(r, def) && GradValid(r);
        }
        CHECK(trunc_ok);  // every shorter prefix fails cleanly, to the default
        CHECK(mrd::GradUnflatten(buf, 3, &r) == mrd::kGradDecodeTruncated);
        CHECK(mrd::GradUnflatten(nullptr, 100, &r) == mrd::kGradDecodeNull && mrd::GradUnflatten(buf, 0, &r) == mrd::kGradDecodeNull);
        bool flip_ok = true;
        for (size_t i = 0; i < sz; ++i)
            for (int bit : {0, 3, 7}) {
                const uint8_t save = buf[i];
                buf[i] = (uint8_t)(buf[i] ^ (1u << bit));
                const int st = mrd::GradUnflatten(buf, sz, &r);
                flip_ok = flip_ok && !mrd::GradDecodeUsable(st) && GradValid(r);
                buf[i] = save;
            }
        CHECK(flip_ok);  // any single-bit corruption is detected
        buf[0] = 'X';
        CHECK(mrd::GradUnflatten(buf, sz, &r) == mrd::kGradDecodeBadMagic);
        buf[0] = 'M';

        // Versions: 0 was never written; 2 may widen the header / the records and exceed 16 stops.
        std::vector<uint8_t> rec;
        for (int i = 0; i < 3; ++i) {
            PutF(rec, 0.2f * (float)i);
            PutF(rec, 0.1f * (float)i);
            PutF(rec, 0.3f);
            PutF(rec, 0.4f);
            PutF(rec, 1.f);
        }
        const std::vector<uint8_t> v1 = Craft(1, 16, 3, 20, rec);
        CHECK(mrd::GradUnflatten(v1.data(), v1.size(), &r) == mrd::kGradDecodeOk && r.n == 3);
        const std::vector<uint8_t> v0 = Craft(0, 16, 3, 20, rec);
        CHECK(mrd::GradUnflatten(v0.data(), v0.size(), &r) == mrd::kGradDecodeBadVersion && mrd::GradEqual(r, def));
        std::vector<uint8_t> rec24;  // a later version: 6 floats per stop (the 6th unknown to us), 24-byte header
        for (int i = 0; i < 3; ++i) {
            PutF(rec24, 0.25f * (float)i);
            PutF(rec24, 0.5f);
            PutF(rec24, 0.25f * (float)i);
            PutF(rec24, 0.75f);
            PutF(rec24, 1.f);
            PutF(rec24, 99.f);
        }
        const std::vector<uint8_t> v2 = Craft(2, 24, 3, 24, rec24);
        CHECK(mrd::GradUnflatten(v2.data(), v2.size(), &r) == mrd::kGradDecodeOk && r.n == 3 && GradValid(r));
        CHECK_NEAR(r.s[1].pos, 0.25f, 1e-6);  // read through ITS offsets and stride
        CHECK_NEAR(r.s[2].g, 0.5f, 1e-6);
        CHECK_NEAR(r.s[2].b, 0.75f, 1e-6);
        CHECK(mrd::GradUnflatten(v2.data(), v2.size() - 1, &r) == mrd::kGradDecodeTruncated);
        std::vector<uint8_t> rec20;  // 20 stops in a v2 file: the first 16 are kept
        for (int i = 0; i < 20; ++i) {
            PutF(rec20, (float)i / 19.f);
            PutF(rec20, 0.5f);
            PutF(rec20, 0.5f);
            PutF(rec20, 0.5f);
            PutF(rec20, 1.f);
        }
        const std::vector<uint8_t> big = Craft(2, 16, 20, 20, rec20);
        CHECK(mrd::GradUnflatten(big.data(), big.size(), &r) == mrd::kGradDecodeClamped && r.n == 16 && GradValid(r));
        const std::vector<uint8_t> bad1 = Craft(1, 16, 17, 20, rec20);  // version 1 may not exceed 16
        CHECK(mrd::GradUnflatten(bad1.data(), bad1.size(), &r) == mrd::kGradDecodeBadCount);
        const std::vector<uint8_t> zero = Craft(1, 16, 0, 20, std::vector<uint8_t>());
        CHECK(mrd::GradUnflatten(zero.data(), zero.size(), &r) == mrd::kGradDecodeBadCount);
        const std::vector<uint8_t> s19 = Craft(1, 16, 3, 19, rec);
        CHECK(mrd::GradUnflatten(s19.data(), s19.size(), &r) == mrd::kGradDecodeBadVersion);
        const std::vector<uint8_t> huge = Craft(2, 16, 65535, 65535, std::vector<uint8_t>());
        CHECK(mrd::GradUnflatten(huge.data(), huge.size(), &r) == mrd::kGradDecodeTruncated);  // claims ~4 GB: size-checked
        // NaN / out-of-range values behind a valid checksum are sanitized, not trusted.
        std::vector<uint8_t> ugly;
        const float vals[10] = {std::nanf(""), 5.f, -2.f, 0.5f, 0.5f, 0.2f, 1.f, 1.f, 1.f, 9.f};
        for (float v : vals) PutF(ugly, v);
        const std::vector<uint8_t> uf = Craft(1, 16, 2, 20, ugly);
        CHECK(mrd::GradUnflatten(uf.data(), uf.size(), &r) == mrd::kGradDecodeOk && GradValid(r) && r.s[0].pos == 0.f);
        // Garbage: random buffers of random sizes (half of them magic-prefixed).
        bool junk_ok = true;
        std::uniform_int_distribution<int> byte(0, 255), len(0, 400);
        for (int it = 0; it < 4000; ++it) {
            std::vector<uint8_t> j((size_t)len(rng));
            for (auto& b : j) b = (uint8_t)byte(rng);
            if ((it & 1) && j.size() >= 12) {
                j[0] = 'M';
                j[1] = 'G';
                j[2] = 'S';
                j[3] = 'T';
                j[4] = (uint8_t)(1 + (it & 2));
                j[5] = 0;
            }
            mrd::GradUnflatten(j.data(), j.size(), &r);
            junk_ok = junk_ok && GradValid(r);
        }
        CHECK(junk_ok);
    }

    // ---- interpolation between keyframed sets
    {
        const GradStops a = GS({0.f, 1.f, 0.f, 0.f, 1.f, 0.5f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f});
        const GradStops b = GS({0.2f, 0.f, 0.f, 0.f, 0.f, 0.5f, 1.f, 1.f, 1.f, 1.f, 0.8f, 1.f, 0.f, 1.f, 0.5f});
        CHECK(mrd::GradEqual(mrd::GradInterp(a, b, 0.0), a) && mrd::GradEqual(mrd::GradInterp(a, b, 1.0), b));
        const GradStops h = mrd::GradInterp(a, b, 0.5);
        CHECK(h.n == 3 && GradValid(h));
        CHECK_NEAR(h.s[0].pos, 0.1f, 1e-6);
        CHECK_NEAR(h.s[0].r, 0.5f, 1e-6);
        CHECK_NEAR(h.s[0].a, 0.5f, 1e-6);
        CHECK_NEAR(h.s[2].pos, 0.9f, 1e-6);
        CHECK(mrd::GradEqual(mrd::GradInterp(a, b, -4.0), a) && mrd::GradEqual(mrd::GradInterp(a, b, 9.0), b));
        CHECK(mrd::GradEqual(mrd::GradInterp(a, b, std::nan("")), a));
        // Different counts: the stop that exists only in B fades in ON the existing curve.
        const GradStops two = def;
        const GradStops three = GS({0.f, 0.f, 0.f, 0.f, 1.f, 0.5f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f});
        const GradStops i0 = mrd::GradInterp(two, three, 0.0), i1 = mrd::GradInterp(two, three, 1.0);
        CHECK(i0.n == 3 && i1.n == 3 && mrd::GradEqual(i1, three));
        const GradStops r0 = mrd::GradInterp(three, two, 1.0);  // the other order
        bool same_curve = true, back_curve = true;
        for (int k = 0; k <= 20; ++k) {
            const float t = (float)k / 20.f;
            same_curve = same_curve && std::fabs(mrd::GradSample(i0, t, false).g - mrd::GradSample(two, t, false).g) < 1e-6f;
            back_curve = back_curve && std::fabs(mrd::GradSample(r0, t, false).g - mrd::GradSample(two, t, false).g) < 1e-6f;
        }
        CHECK(same_curve && back_curve);
        const GradStops mid = mrd::GradInterp(two, three, 0.5), mid2 = mrd::GradInterp(three, two, 0.5);
        CHECK(mrd::GradEqual(mid, mid2));  // symmetric in the two sets
        CHECK_NEAR(mid.s[1].r, 0.5f * 0.5f + 0.5f * 1.f, 1e-6);  // the new stop's red: the curve's 0.5 -> its own 1
        // Random pairs of any counts: always a valid sorted set of max(nA, nB) stops, exact keyframes for equal counts.
        std::mt19937 rng(5);
        bool fuzz_ok = true;
        for (int it = 0; it < 600; ++it) {
            const GradStops x = RandomStops(rng, 1 + it % 16), y = RandomStops(rng, 1 + (it / 16) % 16);
            const double t = (double)(it % 11) / 10.0;
            const GradStops r = mrd::GradInterp(x, y, t);
            fuzz_ok = fuzz_ok && GradValid(r) && r.n == std::max(x.n, y.n);
            if (t == 0.0 && x.n == y.n) fuzz_ok = fuzz_ok && mrd::GradEqual(r, x);
            if (t == 1.0 && x.n == y.n) fuzz_ok = fuzz_ok && mrd::GradEqual(r, y);
        }
        CHECK(fuzz_ok);
    }

    // ---- compare, text print / scan
    {
        std::mt19937 rng(9);
        const GradStops a = RandomStops(rng, 4), b = RandomStops(rng, 4), c = RandomStops(rng, 6);
        CHECK(mrd::GradCompare(a, a) == 0 && mrd::GradCompare(a, b) == -mrd::GradCompare(b, a) && mrd::GradCompare(a, b) != 0);
        CHECK(mrd::GradCompare(a, c) == -1 && mrd::GradCompare(c, a) == 1);
        char text[mrd::kGradPrintMaxBytes];
        GradStops r;
        bool text_ok = true;
        for (int n = 1; n <= 16; ++n) {
            const GradStops g = RandomStops(rng, n);
            const size_t len = mrd::GradPrint(g, false, text, sizeof text);
            text_ok = text_ok && len > 0 && len < sizeof text && text[len] == '\0' && mrd::GradScan(text, len, &r) && r.n == n;
            for (int i = 0; text_ok && i < n; ++i)
                text_ok = std::fabs(r.s[i].pos - g.s[i].pos) < 1e-6f && std::fabs(r.s[i].g - g.s[i].g) < 1e-6f &&
                          std::fabs(r.s[i].a - g.s[i].a) < 1e-6f;
        }
        CHECK(text_ok);
        const GradStops sixteen = RandomStops(rng, 16);
        const size_t full = mrd::GradPrint(sixteen, false, text, sizeof text);
        CHECK(full < mrd::kGradPrintMaxBytes - 8);  // the declared print size is enough
        CHECK(mrd::GradPrint(def, false, text, sizeof text) > 0 &&
              std::strncmp(text, "MRDGradientStops\t2\t0.000000\t0.000000", 36) == 0);
        char tiny[10];
        const size_t cut = mrd::GradPrint(sixteen, false, tiny, sizeof tiny);
        CHECK(cut == 9 && tiny[9] == '\0' && std::strncmp(tiny, "MRDGradie", 9) == 0);  // truncates, NUL-terminated
        CHECK(mrd::GradPrint(sixteen, false, tiny, 0) == 0 && mrd::GradPrint(sixteen, false, nullptr, 10) == 0);
        mrd::GradPrint(a, true, tiny, sizeof tiny);
        CHECK(std::strcmp(tiny, "4 stops") == 0);
        const char* good = "  MRDGradientStops\t2\t0 0 0 0 1\t1,1,1,1,1  ";
        CHECK(mrd::GradScan(good, std::strlen(good), &r) && r.n == 2 && r.s[1].pos == 1.f);
        const char* bad[] = {"", "MRDGradientStop 1 0 0 0 0 1", "MRDGradientStops", "MRDGradientStops 0", "MRDGradientStops 17 0",
                             "MRDGradientStops 2 0 0 0 0 1", "MRDGradientStops 1 0 0 0 0 1 junk", "MRDGradientStops 1 0 0 0 0 x",
                             "MRDGradientStops 1 0 0 0 1.2.3 1", "MRDGradientStops 1 0 0 0 0 1e", "MRDGradientStopsX 1 0 0 0 0 1"};
        bool bad_ok = true;
        for (const char* t : bad) {
            GradStops keep = a;
            bad_ok = bad_ok && !mrd::GradScan(t, std::strlen(t), &keep) && mrd::GradEqual(keep, a);  // output untouched
        }
        CHECK(bad_ok);
        CHECK(!mrd::GradScan(nullptr, 5, &r));
        const char* num = "MRDGradientStops 1 .5 -0 +1 2 0.25";  // leading '.', signs; clamped to 0..1
        CHECK(mrd::GradScan(num, std::strlen(num), &r) && r.s[0].pos == 0.5f && r.s[0].g == 1.f && r.s[0].b == 1.f && r.s[0].a == 0.25f);
    }
}

// The multi-stop gradient render engine (mrd/gradstops_render.h): decoded stops -> pixels.
void TestGradStopsEngine() {
    {
        const int W = 31, H = 4;
        ImageF src(W, H), out(W, H);
        for (int i = 0; i < W * H; ++i) src.px[i] = PxF{1.f, 0.2f, 0.4f, 0.6f};
        mrd::GradStopsArgs a;
        a.sx = 0.5f;
        a.sy = 2.f;
        a.ex = 30.5f;
        a.ey = 2.f;
        // The path the effect takes: flatten -> unflatten -> args.
        uint8_t buf[mrd::kGradFlatMaxBytes];
        const GradStops g = GS({0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f});
        mrd::GradUnflatten(buf, mrd::GradFlatten(g, buf, sizeof buf), &a.stops);
        mrd::GradStopsRender(src.cview(), out.view(), a);
        CHECK_NEAR(out.at(15, 1).red, 0.5f, 1e-6);  // t = 15 / 30
        CHECK_NEAR(out.at(0, 3).green, 0.f, 1e-6);  // t = 0 on the start
        CHECK(out.at(30, 0).blue == 1.f);           // t = 1 on the end
        CHECK(out.at(7, 2).alpha == 1.f);           // opaque stops cover the layer
        // Opacity: a straight mix over an opaque source (PxF = alpha, red, green, blue); zero is the source.
        for (int i = 0; i < W * H; ++i) src.px[i] = PxF{1.f, 0.2f, 0.4f, 0.6f};
        a.opacity = 0.25f;
        mrd::GradStopsRender(src.cview(), out.view(), a);
        CHECK_NEAR(out.at(15, 1).red, 0.2f + (0.5f - 0.2f) * 0.25f, 1e-6);
        CHECK_NEAR(out.at(15, 1).alpha, 1.f, 1e-6);
        a.opacity = 0.f;
        mrd::GradStopsRender(src.cview(), out.view(), a);
        CHECK_NEAR(out.at(15, 1).green, 0.4f, 1e-6);
        CHECK_NEAR(out.at(15, 1).red, 0.2f, 1e-6);
        a.opacity = 1.f;
        // Stop alpha: a half-transparent white over nothing is white at alpha 0.5 ...
        for (int i = 0; i < W * H; ++i) src.px[i] = PxF{0.f, 0.f, 0.f, 0.f};
        a.stops = GS({0.f, 1.f, 1.f, 1.f, 0.5f, 1.f, 1.f, 1.f, 1.f, 0.5f});
        mrd::GradStopsRender(src.cview(), out.view(), a);
        CHECK_NEAR(out.at(9, 1).alpha, 0.5f, 1e-6);
        CHECK_NEAR(out.at(9, 1).red, 1.f, 1e-6);
        // ... and over an opaque black layer it is mid grey.
        for (int i = 0; i < W * H; ++i) src.px[i] = PxF{1.f, 0.f, 0.f, 0.f};
        mrd::GradStopsRender(src.cview(), out.view(), a);
        CHECK_NEAR(out.at(9, 1).red, 0.5f, 1e-6);
        CHECK_NEAR(out.at(9, 1).alpha, 1.f, 1e-6);
        // Smooth interpolation, repeat, mirror and the other shapes reach the stops as defined.
        a.stops = g;
        a.smooth = 1;
        mrd::GradStopsRender(src.cview(), out.view(), a);
        const float u = (7.5f - 0.5f) / 30.f;
        CHECK_NEAR(out.at(7, 0).red, u * u * (3.f - 2.f * u), 1e-6);
        a.smooth = 0;
        CHECK_NEAR(mrd::GradStopsParam(a, 15.5f, 2.f), 0.5f, 1e-6);
        a.ex = 15.5f;  // 15 px long
        a.repeat = 1;
        CHECK_NEAR(mrd::GradStopsParam(a, 23.f, 2.f), 0.5f, 1e-6);  // t = 1.5 -> 0.5
        a.repeat = 2;
        CHECK_NEAR(mrd::GradStopsParam(a, 23.f, 2.f), 0.5f, 1e-6);  // mirror: 1.5 -> 0.5
        CHECK_NEAR(mrd::GradStopsParam(a, 0.5f + 33.f, 2.f), 0.2f, 1e-5);  // 2.2 -> 1.8 -> 0.2
        a.repeat = 0;
        CHECK(mrd::GradStopsParam(a, 100.f, 2.f) == 1.f && mrd::GradStopsParam(a, -50.f, 2.f) == 0.f);
        a.shape = 2;  // radial
        CHECK_NEAR(mrd::GradStopsParam(a, 0.5f, 2.f + 7.5f), 0.5f, 1e-6);
        a.shape = 4;  // reflected
        CHECK_NEAR(mrd::GradStopsParam(a, 0.5f - 7.5f, 2.f), mrd::GradStopsParam(a, 0.5f + 7.5f, 2.f), 1e-6);
        a.shape = 5;  // diamond
        CHECK_NEAR(mrd::GradStopsParam(a, 0.5f + 7.5f, 2.f + 7.5f), 1.f, 1e-6);
        a.shape = 3;  // angular: a quarter turn from the axis
        CHECK_NEAR(mrd::GradStopsParam(a, 0.5f, 2.f + 5.f), 0.25f, 1e-6);
        // Depths: 8 / 16 bit store what 32f computes.
        a.shape = 1;
        a.ex = 30.5f;
        std::vector<mrd::Px8> s8((size_t)W * H, mrd::Px8{255, 0, 0, 0}), o8((size_t)W * H);
        mrd::GradStopsRender(mrd::ConstView<mrd::Px8>{s8.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px8))},
                             mrd::View<mrd::Px8>{o8.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px8))}, a);
        CHECK(o8[(size_t)1 * W + 15].red == 128 && o8[15].alpha == 255 && o8[0].red == 0 && o8[30].red == 255);
        std::vector<mrd::Px16> s16((size_t)W * H, mrd::Px16{32768, 0, 0, 0}), o16((size_t)W * H);
        mrd::GradStopsRender(mrd::ConstView<mrd::Px16>{s16.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px16))},
                             mrd::View<mrd::Px16>{o16.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px16))}, a);
        CHECK(o16[(size_t)1 * W + 15].red == 16384 && o16[15].alpha == 32768);
        // ROI: a window of the layer renders bit-identically to the full frame's crop.
        mrd::GradStopsRender(src.cview(), out.view(), a);
        ImageF part(10, 2);
        mrd::GradStopsArgs b = a;
        b.layer_x0 = 10.f;
        b.layer_y0 = 1.f;
        b.origin_x = 10;
        b.origin_y = 1;
        mrd::GradStopsRender(src.cview(), part.view(), b);
        bool same = true;
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 10; ++x) same = same && part.at(x, y).red == out.at(x + 10, y + 1).red;
        CHECK(same);
        // Dither: zero-mean per-pixel noise within +-amplitude / 2.
        a.dither = 0.04f;
        ImageF dith(W, H);
        mrd::GradStopsRender(src.cview(), dith.view(), a);
        double sum = 0.0, mx = 0.0;
        for (int i = 0; i < W * H; ++i) {
            const double d = dith.px[i].red - out.px[i].red;
            sum += d;
            mx = std::max(mx, std::fabs(d));
        }
        CHECK(std::fabs(sum / (W * H)) < 0.01 && mx <= 0.0200001 && mx > 0.0);
    }
}

// The gradient-stops editor's interaction model (the custom Effect Controls
// control): hit testing, click / drag / delete / colour on a stop set. The AE
// event wiring and DrawBot painting around it (aegl/src/stops_ui.cpp) cannot
// be exercised without the host; everything they decide is decided here.
void TestGradBar() {
    using mrd::GradBarHitTest;
    const mrd::GradBarLayout l = mrd::GradBarLayoutFor(100.f, 50.f, 400.f, 122.f);  // a 300 x 72 control
    CHECK_NEAR(mrd::GradBarX(l, 0.f), l.bar_l, 1e-6);
    CHECK_NEAR(mrd::GradBarX(l, 1.f), l.bar_r, 1e-6);
    CHECK_NEAR(mrd::GradBarPos(l, mrd::GradBarX(l, 0.3f)), 0.3f, 1e-6);
    CHECK(mrd::GradBarPos(l, -1000.f) == 0.f && mrd::GradBarPos(l, 9999.f) == 1.f);
    CHECK(l.bar_l == 112.f && l.bar_r == 388.f && l.bar_b < l.mark_b && l.mark_b < l.sw_t && l.sw_b <= l.bottom && l.text_y + 14.f <= l.bottom);
    const mrd::GradBarLayout tiny = mrd::GradBarLayoutFor(0.f, 0.f, 10.f, 64.f);  // a sliver of a window
    CHECK(tiny.bar_r - tiny.bar_l >= 24.f && mrd::GradBarPos(tiny, tiny.bar_l - 5.f) == 0.f);

    const float my = l.bar_b + 8.f;  // inside the marker strip
    const float by = l.bar_t + 10.f;  // inside the bar
    GradStops g = GS({0.f, 1.f, 0.f, 0.f, 1.f, 0.5f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f});
    // Hit testing.
    CHECK(GradBarHitTest(g, l, mrd::GradBarX(l, 0.5f) + 3.f, my).kind == mrd::kGradHitMarker);
    CHECK(GradBarHitTest(g, l, mrd::GradBarX(l, 0.5f) + 3.f, my).index == 1);
    CHECK(GradBarHitTest(g, l, mrd::GradBarX(l, 0.5f) + 20.f, my).kind == mrd::kGradHitBar);   // empty strip adds
    CHECK(GradBarHitTest(g, l, mrd::GradBarX(l, 0.25f), by).kind == mrd::kGradHitBar);
    CHECK(GradBarHitTest(g, l, l.sw_l + 5.f, l.sw_t + 3.f).kind == mrd::kGradHitSwatch);
    CHECK(GradBarHitTest(g, l, 10.f, 10.f).kind == mrd::kGradHitNone && GradBarHitTest(g, l, 250.f, l.bottom + 40.f).kind == mrd::kGradHitNone);
    GradStops stacked = GS({0.f, 1.f, 0.f, 0.f, 1.f, 0.5f, 0.f, 1.f, 0.f, 1.f, 0.5f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f});
    CHECK(GradBarHitTest(stacked, l, mrd::GradBarX(l, 0.5f), my).index == 2);  // equal positions: the later (on top) one

    mrd::GradEdit e = mrd::GradEditNone();
    // Click on the bar adds a stop with the colour the gradient had there, selects it, starts a drag.
    int r = mrd::GradBarMouseDown(g, l, e, mrd::GradBarX(l, 0.25f), by, 1, false);
    CHECK((r & mrd::kGradEditChanged) && g.n == 4 && e.selected == 1 && e.dragging == 1 && GradValid(g));
    CHECK_NEAR(g.s[1].pos, 0.25f, 1e-4);
    CHECK_NEAR(g.s[1].r, 0.5f, 1e-4);   // red -> green midway
    CHECK_NEAR(g.s[1].g, 0.5f, 1e-4);
    // Drag it right past the next stop: it re-sorts and the selection follows.
    r = mrd::GradBarMouseDrag(g, l, e, mrd::GradBarX(l, 0.7f), my, false);
    CHECK((r & mrd::kGradEditChanged) && e.selected == 2 && e.dragging == 2 && GradValid(g));
    CHECK_NEAR(g.s[2].pos, 0.7f, 1e-4);
    CHECK_NEAR(g.s[2].r, 0.5f, 1e-4);                   // it kept its own colour
    CHECK(g.s[1].pos == 0.5f && g.s[1].g == 1.f);       // the old middle stop is now before it
    r = mrd::GradBarMouseDrag(g, l, e, mrd::GradBarX(l, 0.7f), my, false);   // no movement: nothing to publish
    CHECK((r & mrd::kGradEditChanged) == 0);
    r = mrd::GradBarMouseDrag(g, l, e, 9999.f, my, true);                     // far right, release: clamps to 1
    CHECK((r & mrd::kGradEditChanged) && g.s[3].pos == 1.f && g.n == 4 && e.dragging == -1 && e.selected == 3);
    // Drag out, release outside: deleted. Drag out and back in: kept.
    r = mrd::GradBarMouseDown(g, l, e, mrd::GradBarX(l, 0.5f), my, 1, false);
    CHECK(e.selected == 1 && e.dragging == 1 && g.n == 4);
    r = mrd::GradBarMouseDrag(g, l, e, mrd::GradBarX(l, 0.5f), l.bottom + 100.f, false);
    CHECK(e.drag_out == 1 && (r & mrd::kGradEditRedraw) && !(r & mrd::kGradEditChanged) && g.n == 4);   // a preview only
    r = mrd::GradBarMouseDrag(g, l, e, mrd::GradBarX(l, 0.4f), my, false);
    CHECK(e.drag_out == 0 && (r & mrd::kGradEditChanged) && g.n == 4);
    r = mrd::GradBarMouseDrag(g, l, e, mrd::GradBarX(l, 0.4f), l.top - 60.f, false);
    r = mrd::GradBarMouseDrag(g, l, e, mrd::GradBarX(l, 0.4f), l.top - 60.f, true);   // released above the control
    CHECK((r & mrd::kGradEditChanged) && g.n == 3 && e.selected == -1 && e.dragging == -1 && e.drag_out == 0 && GradValid(g));
    // At two stops a drag-out cannot delete.
    GradStops two = mrd::GradDefault();
    mrd::GradEdit e2 = mrd::GradEditNone();
    mrd::GradBarMouseDown(two, l, e2, mrd::GradBarX(l, 1.f), my, 1, false);
    mrd::GradBarMouseDrag(two, l, e2, 50.f, l.bottom + 80.f, false);
    r = mrd::GradBarMouseDrag(two, l, e2, 50.f, l.bottom + 80.f, true);
    CHECK(!(r & mrd::kGradEditChanged) && two.n == 2 && two.s[1].pos == 1.f);
    // Option-click deletes a marker; double click asks for the colour picker; the swatch too.
    GradStops three = GS({0.f, 1.f, 0.f, 0.f, 1.f, 0.5f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f});
    mrd::GradEdit e3 = mrd::GradEditNone();
    r = mrd::GradBarMouseDown(three, l, e3, mrd::GradBarX(l, 0.5f), my, 1, true);
    CHECK((r & mrd::kGradEditChanged) && three.n == 2 && e3.selected == -1);
    r = mrd::GradBarMouseDown(three, l, e3, mrd::GradBarX(l, 1.f), my, 1, true);   // at two: select, not delete
    CHECK(!(r & mrd::kGradEditChanged) && three.n == 2 && e3.selected == 1);
    r = mrd::GradBarMouseDown(three, l, e3, mrd::GradBarX(l, 0.f), my, 2, false);
    CHECK((r & mrd::kGradEditPickColor) && !(r & mrd::kGradEditChanged) && e3.selected == 0);
    e3.dragging = -1;
    r = mrd::GradBarMouseDown(three, l, e3, l.sw_l + 4.f, l.sw_t + 4.f, 1, false);
    CHECK((r & mrd::kGradEditPickColor) && e3.selected == 0);
    mrd::GradEdit none = mrd::GradEditNone();
    CHECK(mrd::GradBarMouseDown(three, l, none, l.sw_l + 4.f, l.sw_t + 4.f, 1, false) == mrd::kGradEditNothing);   // no selection: no picker
    // The picked colour replaces rgb and keeps alpha.
    three.s[0].a = 0.4f;
    r = mrd::GradBarApplyColor(three, e3, 0.1f, 0.2f, 0.3f);
    CHECK((r & mrd::kGradEditChanged) && three.s[0].r == 0.1f && three.s[0].b == 0.3f && three.s[0].a == 0.4f);
    // Delete key.
    GradStops four = GS({0.f, 1.f, 0.f, 0.f, 1.f, 0.3f, 0.f, 1.f, 0.f, 1.f, 0.6f, 0.f, 0.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f});
    mrd::GradEdit e4 = mrd::GradEditNone();
    CHECK(mrd::GradBarDeleteKey(four, e4) == mrd::kGradEditNothing);               // nothing selected
    mrd::GradBarMouseDown(four, l, e4, mrd::GradBarX(l, 0.3f), my, 1, false);
    CHECK((mrd::GradBarDeleteKey(four, e4) & mrd::kGradEditChanged) && four.n == 3 && e4.selected == -1);
    // A full set: a click on the bar selects the nearest instead of adding.
    GradStops full = GS({});
    full.n = 16;
    for (int i = 0; i < 16; ++i) full.s[i] = GradStop{(float)i / 15.f, 0.5f, 0.5f, 0.5f, 1.f};
    mrd::GradNormalize(full);
    mrd::GradEdit ef = mrd::GradEditNone();
    r = mrd::GradBarMouseDown(full, l, ef, mrd::GradBarX(l, 0.5f) + 9.f, by, 1, false);
    CHECK(!(r & mrd::kGradEditChanged) && full.n == 16 && ef.selected >= 0);
    // A selection past the end (after an undo shrank the set) is dropped.
    mrd::GradEdit stale{9, 12, 1};
    mrd::GradEditClamp(four, stale);
    CHECK(stale.selected == -1 && stale.dragging == -1 && stale.drag_out == 0);
    // Random sessions: whatever the user does, the set stays valid (2..16 stops, sorted, in range).
    std::mt19937 rng(321);
    bool session_ok = true;
    for (int s = 0; s < 40; ++s) {
        GradStops sg = mrd::GradDefault();
        mrd::GradEdit se = mrd::GradEditNone();
        for (int step = 0; step < 300; ++step) {
            const float x = l.left - 40.f + (float)(rng() % 400), y = l.top - 60.f + (float)(rng() % 200);
            switch (rng() % 5) {
                case 0: mrd::GradBarMouseDown(sg, l, se, x, y, 1 + (int)(rng() % 2), (rng() % 7) == 0); break;
                case 1: mrd::GradBarMouseDrag(sg, l, se, x, y, false); break;
                case 2: mrd::GradBarMouseDrag(sg, l, se, x, y, true); break;
                case 3: mrd::GradBarDeleteKey(sg, se); break;
                default: mrd::GradBarApplyColor(sg, se, (float)(rng() % 100) / 99.f, 0.5f, 0.25f); break;
            }
            session_ok = session_ok && GradValid(sg) && sg.n >= mrd::kMinGradStops && se.selected < sg.n && se.dragging < sg.n;
        }
    }
    CHECK(session_ok);
}

// ---------------------------------------------------------------- depth estimation engine (mrd/depth.h)

// The estimator on a window of 8-bit frames (cur = the centre frame's index, symmetric triangle weights):
// the exported near-ness (white = near, 0..1) of the centre frame, float, no quantization.
std::vector<float> DepthMap(const std::vector<std::vector<mrd::Px8>>& fr, int W, int H, int cur,
                            mrd::DepthWork* keep = nullptr, float parallax = 1.f, const mrd::DepthBackend* be = nullptr) {
    const int n = (int)fr.size();
    std::vector<mrd::ConstView<mrd::Px8>> v((size_t)n);
    for (int k = 0; k < n; ++k) v[(size_t)k] = {fr[(size_t)k].data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px8))};
    mrd::DepthArgs a;
    a.lw = (float)W;
    a.lh = (float)H;
    a.n = n;
    a.cur = cur;
    a.near_is_white = 1;
    a.parallax = parallax;
    const int radius = std::max(cur, n - 1 - cur);  // triangle weights 1 - |offset| / (radius + 1)
    for (int k = 0; k < n; ++k) {
        const int o = k - cur;
        a.tw[k] = 1.f - (float)(o < 0 ? -o : o) / (float)(radius + 1);
    }
    std::vector<PxF> out((size_t)W * H);
    const mrd::View<PxF> dv{out.data(), W, H, (std::ptrdiff_t)(W * sizeof(PxF))};
    mrd::DepthWork local;
    mrd::DepthWork& w = keep ? *keep : local;
    mrd::DepthAnalyze(v.data(), a, w, be);
    mrd::DepthSynthesize(v[(size_t)cur], a, w, dv);
    std::vector<float> m((size_t)W * H);
    for (size_t i = 0; i < m.size(); ++i) m[i] = out[i].red;
    return m;
}

void TestDepth() {
    // ---- the grid: ~480 cells on the long side whatever the layer's size; a half-resolution preview shares it.
    {
        const mrd::DepthGrid a = mrd::DepthGridFor(1920.f, 1080.f), b = mrd::DepthGridFor(960.f, 540.f);
        CHECK(a.cell == 4 && a.wc == 480 && a.hc == 270);
        CHECK(b.cell == 2 && b.wc == 480 && b.hc == 270);
        const mrd::DepthGrid c = mrd::DepthGridFor(100.f, 50.f), d = mrd::DepthGridFor(7680.f, 4320.f), e = mrd::DepthGridFor(1.f, 1.f);
        CHECK(c.cell == 1 && c.wc == 100 && c.hc == 50);
        CHECK(d.cell == 16 && d.wc == 480 && d.hc == 270);
        CHECK(e.cell == 1 && e.wc == 1 && e.hc == 1);
        const mrd::DepthGrid f = mrd::DepthGridFor(500.f, 282.f);  // partial cells at the right / bottom
        CHECK(f.cell == 2 && f.wc == 250 && f.hc == 141);
    }

    // ---- stage 1: a cell's mean color / alpha and its luma statistics.
    {
        const int W = 8, H = 8;
        std::vector<mrd::Px8> flat((size_t)W * H, mrd::Px8{255, 200, 100, 50}), chk((size_t)W * H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) chk[(size_t)y * W + x] = ((x + y) & 1) ? mrd::Px8{255, 255, 255, 255} : mrd::Px8{255, 0, 0, 0};
        const mrd::DepthGrid g = mrd::DepthGridFor((float)W, (float)H);  // cell 1
        PxF A;
        mrd::DepthStat B;
        const mrd::ConstView<mrd::Px8> vf{flat.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px8))};
        mrd::DepthDownCell(vf, 0, 0, g, 3, 3, &A, &B);
        CHECK_NEAR(A.red, 200.f / 255.f, 1e-6);
        CHECK_NEAR(A.green, 100.f / 255.f, 1e-6);
        CHECK_NEAR(A.alpha, 1.f, 1e-6);
        CHECK_NEAR(B.var, 0.0, 1e-6);  // (a fused multiply-add may leave an ulp of E[Y^2] - E[Y]^2)
        CHECK(B.g1 == 0.f && B.g2 == 0.f);
        // On a 2-cell grid over a checkerboard: variance 0.25, mean |dY| at lag 1 = 1, at lag 2 = 0.
        const mrd::DepthGrid g2 = mrd::DepthGridFor(1000.f, 8.f);  // cell 3 (long side 1000 / 480)
        CHECK(g2.cell == 3);
        const mrd::ConstView<mrd::Px8> vc{chk.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px8))};
        mrd::DepthGrid g3;
        g3.lwI = W; g3.lhI = H; g3.cell = 4; g3.wc = 2; g3.hc = 2;
        mrd::DepthDownCell(vc, 0, 0, g3, 0, 0, &A, &B);
        CHECK_NEAR(B.var, 0.25f, 1e-6);
        CHECK_NEAR(B.g1, 1.f, 1e-6);
        CHECK_NEAR(B.g2, 0.f, 1e-6);
        // A cell off the layer's frame world: alpha 0, no division by zero.
        mrd::DepthDownCell(vc, 100, 100, g3, 0, 0, &A, &B);
        CHECK(A.alpha == 0.f && A.red == 0.f && B.var == 0.f);
    }

    // ---- stage 2: the temporal bilateral average keeps a moving cell's own frame.
    {
        PxF a0{1.f, 0.5f, 0.5f, 0.5f}, a1{1.f, 0.5f, 0.5f, 0.5f}, a2{1.f, 0.9f, 0.9f, 0.9f};  // frame 2 differs strongly
        mrd::DepthStat b0{0.01f, 0.1f, 0.2f, 0.f}, b1{0.03f, 0.3f, 0.4f, 0.f}, b2{0.5f, 0.5f, 0.5f, 0.f};
        const PxF* A[3] = {&a0, &a1, &a2};
        const mrd::DepthStat* B[3] = {&b0, &b1, &b2};
        const float tw[3] = {1.f, 1.f, 1.f};
        PxF oA;
        mrd::DepthStat oB;
        mrd::DepthTemporalCell(A, B, tw, 3, 0, 0.08f, 0, &oA, &oB);
        // frame 1 (same color) averages in fully; frame 2 (0.4 away at 0.08 sigma) is gated out.
        CHECK_NEAR(oB.var, 0.02f, 1e-4);
        CHECK_NEAR(oB.g1, 0.2f, 1e-4);
        CHECK_NEAR(oA.red, 0.5f, 1e-4);
        // an absent frame (null) and a zero weight are skipped
        const PxF* A2[3] = {&a0, nullptr, &a2};
        const float tw2[3] = {1.f, 1.f, 0.f};
        mrd::DepthTemporalCell(A2, B, tw2, 3, 0, 0.08f, 0, &oA, &oB);
        CHECK_NEAR(oB.var, 0.01f, 1e-6);
    }

    // ---- export mapping: polarity, contrast about 0.5, gamma.
    {
        mrd::DepthArgs a;
        a.near_is_white = 1;
        CHECK_NEAR(mrd::DepthExport(0.8f, a), 0.8f, 1e-6);
        a.near_is_white = 0;
        CHECK_NEAR(mrd::DepthExport(0.8f, a), 0.2f, 1e-6);
        a.near_is_white = 1;
        a.contrast = 2.f;
        CHECK_NEAR(mrd::DepthExport(0.6f, a), 0.7f, 1e-6);
        CHECK_NEAR(mrd::DepthExport(0.9f, a), 1.f, 1e-6);
        a.contrast = 1.f;
        a.gamma = 2.f;
        CHECK_NEAR(mrd::DepthExport(0.5f, a), 0.25f, 1e-6);
    }

    // ---- ground-truth scenes: Spearman, sky, boxes, edges, stability.
    const int W = 480, H = 270;
    depthscene::Spec sp = depthscene::DefaultSpec(W, H);
    depthscene::Frame g0, gp, gm;
    depthscene::Render(sp, 0.f, &g0);
    depthscene::Render(sp, 0.12f, &gp);
    depthscene::Render(sp, -0.12f, &gm);
    const std::vector<mrd::Px8> p0 = depthscene::ToPx8(g0, 0.01f, 1, 1.f);
    const std::vector<mrd::Px8> pp = depthscene::ToPx8(gp, 0.01f, 2, 1.f);
    const std::vector<mrd::Px8> pm = depthscene::ToPx8(gm, 0.01f, 3, 1.f);
    std::vector<float> gt((size_t)W * H);
    for (size_t i = 0; i < gt.size(); ++i) gt[i] = 1.f / g0.z[i];
    auto nonSky = [&](const std::vector<float>& e, std::vector<float>* ge) {
        std::vector<float> o;
        ge->clear();
        for (size_t i = 0; i < e.size(); ++i)
            if (g0.z[i] < 1e3f) {
                o.push_back(e[i]);
                ge->push_back(gt[i]);
            }
        return o;
    };
    mrd::DepthWork w1;
    const std::vector<float> single = DepthMap({p0}, W, H, 0, &w1);
    const double sp1 = depthscene::Spearman(single, gt);
    std::vector<float> gtn;
    const double sp1n = depthscene::Spearman(nonSky(single, &gtn), gtn);
    std::printf("  depth: single frame Spearman %.4f (non-sky %.4f)\n", sp1, sp1n);
    CHECK(sp1 > 0.90);
    CHECK(sp1n > 0.75);
    CHECK_NEAR(w1.horizon, 0.40, 0.02);  // the scene's horizon is at 0.40 of the height: found from the sky
    // the sky is far (dark), the foreground ground near (bright)
    {
        double sky = 0, ground = 0;
        int ns = 0, ng = 0;
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < W; ++x) sky += single[(size_t)y * W + x], ++ns;
        for (int y = H - 20; y < H; ++y)
            for (int x = 0; x < W; ++x) ground += single[(size_t)y * W + x], ++ng;
        std::printf("  depth: mean near-ness sky %.3f, nearest ground %.3f\n", sky / ns, ground / ng);
        CHECK(sky / ns < 0.25);
        CHECK(ground / ng > 0.75);
    }

    // with motion parallax (a translating camera): the nearer boxes separate from the ground behind them
    mrd::DepthWork w3;
    const std::vector<float> par = DepthMap({pm, p0, pp}, W, H, 1, &w3);
    const double sp3 = depthscene::Spearman(par, gt);
    const double sp3n = depthscene::Spearman(nonSky(par, &gtn), gtn);
    std::printf("  depth: 3-frame parallax Spearman %.4f (non-sky %.4f), pairs used %d\n", sp3, sp3n, w3.pairs_used);
    CHECK(w3.pairs_used == 2);
    CHECK(sp3 > 0.93);
    CHECK(sp3n > 0.88);
    CHECK(sp3n > sp1n);
    // and a static camera gives no parallax: the same frames, no pair used, the monocular result
    {
        mrd::DepthWork ws;
        const std::vector<float> still = DepthMap({p0, p0, p0}, W, H, 1, &ws);
        CHECK(ws.pairs_used == 0);
        CHECK(depthscene::Spearman(still, gt) > 0.90);
    }
    // sky: parallax never lifts it (the detected sky band is far whatever its clouds' vectors say)
    {
        double sky = 0;
        int ns = 0;
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < W; ++x) sky += par[(size_t)y * W + x], ++ns;
        std::printf("  depth: mean near-ness of the sky with parallax %.3f\n", sky / ns);
        CHECK(sky / ns < 0.2);
    }
    // two frames only (the first / last frame of a clip: one neighbour): one pair, still a clear gain over a single frame
    {
        mrd::DepthWork wa, wb;
        const std::vector<float> first = DepthMap({p0, pp}, W, H, 0, &wa);
        const std::vector<float> last = DepthMap({pm, p0}, W, H, 1, &wb);
        const double s2 = depthscene::Spearman(first, gt), s2n = depthscene::Spearman(nonSky(first, &gtn), gtn);
        const double e2 = depthscene::Spearman(last, gt), e2n = depthscene::Spearman(nonSky(last, &gtn), gtn);
        std::printf("  depth: 2-frame parallax Spearman %.4f (non-sky %.4f) first frame, %.4f (%.4f) last frame\n", s2, s2n, e2, e2n);
        CHECK(wa.pairs_used == 1 && wb.pairs_used == 1);
        CHECK(s2 > 0.93 && s2n > 0.88 && s2n > sp1n + 0.05);
        CHECK(e2 > 0.93 && e2n > 0.88 && e2n > sp1n + 0.05);
    }
    // motion below the gate (a camera creeping 3 cm a frame: under 1.5 px of residual motion at the working grid
    // for the nearest box): no pair is used and the result is the monocular one
    {
        depthscene::Frame gs;
        depthscene::Render(sp, 0.03f, &gs);
        const std::vector<mrd::Px8> ps = depthscene::ToPx8(gs, 0.01f, 4, 1.f);
        mrd::DepthWork wsl;
        const std::vector<float> slow = DepthMap({p0, ps}, W, H, 0, &wsl);
        std::printf("  depth: 3 cm dolly: pairs used %d, Spearman %.4f (non-sky %.4f)\n", wsl.pairs_used,
                    depthscene::Spearman(slow, gt), depthscene::Spearman(nonSky(slow, &gtn), gtn));
        CHECK(wsl.pairs_used == 0);
        CHECK(depthscene::Spearman(slow, gt) > 0.90);
    }
    // camera moves that carry no depth: a lens zoom and a camera roll move the picture by a similarity about its
    // centre. The isotropy gate alone let a +-3 % zoom through on a 16:9 frame (the residual's x extent is 1.8 x
    // its y extent): non-sky 0.81 -> 0.32. The similarity gate rejects both; the result stays the monocular one.
    {
        auto warp = [&](const std::vector<mrd::Px8>& f, float sc, float roll_deg) {
            std::vector<mrd::Px8> o(f.size());
            const float c = std::cos(roll_deg * 0.0174533f), sn = std::sin(roll_deg * 0.0174533f);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const float dx = ((float)x + 0.5f - 0.5f * W) / sc, dy = ((float)y + 0.5f - 0.5f * H) / sc;
                    const float sx = c * dx + sn * dy + 0.5f * W, sy = -sn * dx + c * dy + 0.5f * H;
                    const int ix = std::min(std::max((int)sx, 0), W - 1), iy = std::min(std::max((int)sy, 0), H - 1);
                    o[(size_t)y * W + x] = f[(size_t)iy * W + ix];
                }
            return o;
        };
        const struct { const char* name; float sc, roll; } moves[] = {{"zoom +-3 %", 1.03f, 0.f}, {"roll +-1 deg", 1.f, 1.f}};
        for (const auto& mv : moves) {
            mrd::DepthWork wz;
            const std::vector<float> z = DepthMap({warp(p0, 1.f / mv.sc, -mv.roll), p0, warp(p0, mv.sc, mv.roll)}, W, H, 1, &wz);
            const double zn = depthscene::Spearman(nonSky(z, &gtn), gtn);
            std::printf("  depth: %s, 3 frames: non-sky %.4f (single frame %.4f); pair confidence %.3f / %.3f, similarity share %.2f / %.2f\n",
                        mv.name, zn, sp1n, wz.pair_stats[0].conf, wz.pair_stats[1].conf, wz.pair_stats[0].sim, wz.pair_stats[1].sim);
            CHECK(wz.pair_stats[0].conf < 0.1f && wz.pair_stats[1].conf < 0.1f);
            CHECK(wz.pair_stats[0].sim > 0.7f && wz.pair_stats[1].sim > 0.7f);
            CHECK(zn > sp1n - 0.03);
        }
        // and a dolly alone is not mistaken for one
        CHECK(w3.pair_stats[0].sim < 0.2f && w3.pair_stats[1].sim < 0.2f);
    }
    // box ordering by mean near-ness over each box's interior (eroded 3 px): z 5 > z 9 > z 16
    {
        double mean[3] = {0, 0, 0};
        int cnt[3] = {0, 0, 0};
        for (int y = 3; y < H - 3; ++y)
            for (int x = 3; x < W - 3; ++x)
                for (int b = 0; b < 3; ++b) {
                    const float z = sp.boxes[(size_t)b].z;
                    bool in = true;
                    for (int dy = -3; dy <= 3 && in; ++dy)
                        for (int dx = -3; dx <= 3 && in; ++dx) in = g0.z[(size_t)(y + dy) * W + x + dx] == z;
                    if (in) {
                        mean[b] += par[(size_t)y * W + x];
                        ++cnt[b];
                    }
                }
        for (int b = 0; b < 3; ++b) mean[b] = cnt[b] ? mean[b] / cnt[b] : -1.0;
        std::printf("  depth: parallax box means (z 5 / 9 / 16): %.3f %.3f %.3f\n", mean[0], mean[1], mean[2]);
        CHECK(cnt[0] > 500 && cnt[1] > 500 && cnt[2] > 100);
        CHECK(mean[0] > mean[1] + 0.03 && mean[1] > mean[2] + 0.03);
    }
    // depth-edge alignment: along the near box's left edge the estimate's strongest step lies within 3 px of the
    // true edge, where the flow's own ramp is 8-16 px wide (the guided filter follows the picture's edges)
    {
        double err = 0, jump = 0;
        int rows = 0;
        for (int y = 150; y < 240; ++y) {
            // the box's left edge: where the true z first drops to 5 going right
            int tx = -1;
            for (int x = 60; x < 160; ++x)
                if (g0.z[(size_t)y * W + x] == 5.f && g0.z[(size_t)y * W + x - 1] != 5.f) {
                    tx = x;
                    break;
                }
            if (tx < 0) continue;
            int best = tx;
            float bv = -1.f;
            for (int x = tx - 6; x <= tx + 6; ++x) {
                const float d = std::fabs(par[(size_t)y * W + x + 1] - par[(size_t)y * W + x - 1]);
                if (d > bv) {
                    bv = d;
                    best = x;
                }
            }
            err += std::abs(best - tx);
            jump += par[(size_t)y * W + tx + 4] - par[(size_t)y * W + tx - 4];
            ++rows;
        }
        std::printf("  depth: edge alignment: mean |offset| %.2f px, mean step %.3f over %d rows\n", err / std::max(rows, 1), jump / std::max(rows, 1), rows);
        CHECK(rows > 60);
        CHECK(err / rows < 3.0);
        CHECK(jump / rows > 0.03);
    }

    // temporal stability on a static scene: independent sensor noise and +-3% exposure flicker every frame; the
    // exported map of consecutive frames barely changes, and far less than without the temporal window.
    {
        const int N = 9;
        std::vector<std::vector<mrd::Px8>> seq((size_t)N);
        for (int k = 0; k < N; ++k) seq[(size_t)k] = depthscene::ToPx8(g0, 0.02f, 50u + (uint32_t)k, 1.f + 0.03f * std::sin(2.1f * (float)k));
        double d5 = 0, d1 = 0;
        int pairs = 0;
        std::vector<float> prev5, prev1;
        for (int c = 2; c <= 6; ++c) {
            const std::vector<std::vector<mrd::Px8>> win5(seq.begin() + (c - 2), seq.begin() + (c + 3));
            const std::vector<float> m5 = DepthMap(win5, W, H, 2);
            const std::vector<float> m1 = DepthMap({seq[(size_t)c]}, W, H, 0);
            if (!prev5.empty()) {
                double s5 = 0, s1 = 0;
                for (size_t i = 0; i < m5.size(); ++i) {
                    s5 += std::fabs(m5[i] - prev5[i]);
                    s1 += std::fabs(m1[i] - prev1[i]);
                }
                d5 += s5 / (double)m5.size();
                d1 += s1 / (double)m1.size();
                ++pairs;
            }
            prev5 = m5;
            prev1 = m1;
        }
        d5 /= pairs;
        d1 /= pairs;
        std::printf("  depth: frame-to-frame |change| on a static noisy scene: %.5f with a 5-frame window, %.5f without\n", d5, d1);
        CHECK(d5 < 0.003);
        CHECK(d5 < 0.7 * d1);
    }

    // temporal stability under a MOVING camera (a 0.1 m dolly per frame, sensor noise 0.02, +-3 % exposure flicker,
    // 3-frame windows): the parallax cue is built from integer block vectors that move by whole working pixels, so
    // it shimmers far more than the static case (0.0014) — reported, with a bound that a regression would cross.
    {
        const int N = 7;
        std::vector<depthscene::Frame> fr((size_t)N);
        std::vector<std::vector<mrd::Px8>> px((size_t)N);
        for (int k = 0; k < N; ++k) {
            depthscene::Render(sp, (float)k * 0.10f, &fr[(size_t)k]);
            px[(size_t)k] = depthscene::ToPx8(fr[(size_t)k], 0.02f, 70u + (uint32_t)k, 1.f + 0.03f * std::sin(2.1f * (float)k));
        }
        std::vector<float> prev;
        double change = 0, skychange = 0, sps = 0, spn = 0;
        long skyn = 0;
        int pairs = 0;
        for (int c = 1; c <= N - 2; ++c) {
            const std::vector<float> m = DepthMap({px[(size_t)c - 1], px[(size_t)c], px[(size_t)c + 1]}, W, H, 1);
            std::vector<float> gc(m.size()), gl, ml;
            for (size_t i = 0; i < m.size(); ++i) gc[i] = 1.f / fr[(size_t)c].z[i];
            for (size_t i = 0; i < m.size(); ++i)
                if (fr[(size_t)c].z[i] < 1e3f) {
                    ml.push_back(m[i]);
                    gl.push_back(gc[i]);
                }
            sps += depthscene::Spearman(m, gc);
            spn += depthscene::Spearman(ml, gl);
            if (!prev.empty()) {
                double s = 0, ssky = 0;
                for (size_t i = 0; i < m.size(); ++i) {
                    s += std::fabs(m[i] - prev[i]);
                    if (fr[(size_t)c].z[i] > 1e3f) {
                        ssky += std::fabs(m[i] - prev[i]);
                        ++skyn;
                    }
                }
                change += s / (double)m.size();
                skychange += ssky;
                ++pairs;
            }
            prev = m;
        }
        change /= pairs;
        skychange /= (double)skyn;
        std::printf("  depth: moving camera (0.1 m / frame): Spearman %.4f (non-sky %.4f), frame-to-frame |change| %.4f (sky %.4f)\n",
                    sps / (N - 2), spn / (N - 2), change, skychange);
        CHECK(sps / (N - 2) > 0.93 && spn / (N - 2) > 0.88);
        CHECK(change < 0.035);
        CHECK(skychange < 0.01);
    }

    // the render of a window equals the crop of the whole render (ROI independence: the grid, the statistics
    // and the guide never depend on the window; only dst's placement does)
    {
        std::vector<mrd::ConstView<mrd::Px8>> v{{p0.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px8))}};
        mrd::DepthArgs a;
        a.lw = (float)W;
        a.lh = (float)H;
        a.near_is_white = 1;
        std::vector<PxF> full((size_t)W * H), win(97 * 61);
        mrd::DepthRender(v.data(), a, mrd::View<PxF>{full.data(), W, H, (std::ptrdiff_t)(W * sizeof(PxF))});
        a.layer_x0 = 33.f;
        a.layer_y0 = 71.f;
        a.origin_x = 33;
        a.origin_y = 71;
        mrd::DepthRender(v.data(), a, mrd::View<PxF>{win.data(), 97, 61, (std::ptrdiff_t)(97 * sizeof(PxF))});
        bool same = true;
        for (int y = 0; y < 61; ++y)
            for (int x = 0; x < 97; ++x) same = same && win[(size_t)y * 97 + x].red == full[(size_t)(y + 71) * W + x + 33].red;
        CHECK(same);
    }
    // deterministic: the same frames give bit-identical maps
    {
        const std::vector<float> again = DepthMap({p0}, W, H, 0);
        CHECK(again == single);
    }

    // ---- the backend seam: any backend's near-ness goes through the same guided upsampling and export.
    {
        class Ramp final : public mrd::DepthBackend {
        public:
            const char* Name() const override { return "ramp"; }
            void EstimateWork(const mrd::DepthArgs&, mrd::DepthWork& w) const override {
                w.near.assign((size_t)w.grid.wc * w.grid.hc, 0.f);
                for (int j = 0; j < w.grid.hc; ++j)
                    for (int i = 0; i < w.grid.wc; ++i) w.near[(size_t)j * w.grid.wc + i] = (float)j / (float)(w.grid.hc - 1);
            }
        } ramp;
        const int w2 = 64, h2 = 48;
        std::vector<mrd::Px8> flat((size_t)w2 * h2, mrd::Px8{255, 120, 120, 120});
        const std::vector<float> m = DepthMap({flat}, w2, h2, 0, nullptr, 1.f, &ramp);
        // a flat picture carries no edges: the guided filter returns the window mean of the ramp (the first 9 of
        // 48 rows at the top: mean row 4 -> 4 / 47)
        CHECK_NEAR(m[(size_t)0 * w2 + 10], 4.0 / 47.0, 0.01);
        CHECK_NEAR(m[(size_t)(h2 - 1) * w2 + 10], 1.0 - 4.0 / 47.0, 0.01);
        CHECK(m[(size_t)(h2 / 2) * w2 + 10] > 0.4 && m[(size_t)(h2 / 2) * w2 + 10] < 0.6);
        CHECK(std::string(ramp.Name()) == "ramp" && std::string(mrd::MakeClassicalDepthBackend()->Name()) == "classical multi-cue");
    }

    // ---- degenerate inputs: no NaN / inf, always inside 0..1.
    {
        auto bounded = [](const std::vector<float>& m) {
            for (float v : m)
                if (!(v >= 0.f && v <= 1.f)) return false;
            return true;
        };
        for (const mrd::Px8 px : {mrd::Px8{255, 0, 0, 0}, mrd::Px8{0, 0, 0, 0}, mrd::Px8{255, 255, 255, 255}}) {
            for (const int sz : {1, 2, 5, 17}) {
                std::vector<mrd::Px8> f((size_t)sz * (sz + 3), px);
                CHECK(bounded(DepthMap({f}, sz, sz + 3, 0)));
                CHECK(bounded(DepthMap({f, f, f}, sz, sz + 3, 1)));
            }
        }
        // a frame that does not exist (weight 0) is skipped, not read
        std::vector<mrd::Px8> f((size_t)40 * 30, mrd::Px8{255, 90, 90, 90});
        std::vector<mrd::ConstView<mrd::Px8>> v(3);
        v[1] = {f.data(), 40, 30, (std::ptrdiff_t)(40 * sizeof(mrd::Px8))};
        mrd::DepthArgs a;
        a.lw = 40.f;
        a.lh = 30.f;
        a.n = 3;
        a.cur = 1;
        a.tw[0] = 0.f;
        a.tw[1] = 1.f;
        a.tw[2] = 0.f;
        std::vector<PxF> out(40 * 30);
        mrd::DepthRender(v.data(), a, mrd::View<PxF>{out.data(), 40, 30, (std::ptrdiff_t)(40 * sizeof(PxF))});
        CHECK(out[0].red >= 0.f && out[0].red <= 1.f);

        // a window with no pixels for the current frame, or no weight on it, is read as an empty centre frame
        // (it used to dereference a null cell array)
        std::vector<mrd::ConstView<mrd::Px8>> v2(3);
        v2[0] = {f.data(), 40, 30, (std::ptrdiff_t)(40 * sizeof(mrd::Px8))};
        v2[2] = v2[0];
        mrd::DepthArgs b = a;
        b.tw[0] = b.tw[2] = 0.5f;
        b.tw[1] = 1.f;  // frame 1 (the current one) has no pixels
        mrd::DepthRender(v2.data(), b, mrd::View<PxF>{out.data(), 40, 30, (std::ptrdiff_t)(40 * sizeof(PxF))});
        CHECK(out[0].red >= 0.f && out[0].red <= 1.f && out[40 * 30 - 1].red >= 0.f && out[40 * 30 - 1].red <= 1.f);
        b.tw[1] = 0.f;  // ... and weight 0
        mrd::DepthRender(v.data(), b, mrd::View<PxF>{out.data(), 40, 30, (std::ptrdiff_t)(40 * sizeof(PxF))});
        CHECK(out[0].red >= 0.f && out[0].red <= 1.f);
        b.n = 20;  // a window longer than the engine's: clamped (the caller still supplies b.n frames)
        b.cur = 15;
        const std::vector<mrd::ConstView<mrd::Px8>> v20(20, v2[0]);
        mrd::DepthRender(v20.data(), b, mrd::View<PxF>{out.data(), 40, 30, (std::ptrdiff_t)(40 * sizeof(PxF))});
        CHECK(out[0].red >= 0.f && out[0].red <= 1.f);
    }
}

// MRD Z Defocus, Depth Source = Estimated, on the CPU: the estimator's far = white plane read by the relief engine's
// depth-blur mode (what effects/z_defocus/render.cpp composes). A ground plane receding to a horizon, focus at
// mid distance: that band stays sharp, the near foreground and the far ground blur.
// ---------------------------------------------------------------- the neural depth backend (mrd/depth_net.h), with fake networks

namespace {

// A fake network: the image's red channel (0..1) through an affine map that depends on the picture's content (what a
// per-image min-max normalization does to a real network's output), counting its predictions.
class FakeNet : public mrd::DepthNet {
public:
    explicit FakeNet(bool jitter = false, bool ready = true) : jitter_(jitter), ready_(ready) {}
    const char* Name() const override { return "fake"; }
    bool Ready() const override { return ready_; }
    const char* Status() const override { return ready_ ? "" : "fake model missing"; }
    bool Predict(const std::uint8_t* bgra, float* out) const override {
        const int n = ++calls_;
        if (fail_at_ == n) return false;
        float a = 1.f, b = 0.f;
        if (jitter_) {
            std::uint64_t h = 1469598103934665603ull;
            for (int i = 0; i < mrd::kNetW * mrd::kNetH * 4; i += 61) h = (h ^ bgra[i]) * 1099511628211ull;
            a = 0.5f + (float)(h & 0xFF) / 255.f;          // 0.5 .. 1.5
            b = -0.3f + 0.6f * (float)((h >> 8) & 0xFF) / 255.f;
        }
        for (int i = 0; i < mrd::kNetW * mrd::kNetH; ++i) out[i] = a * ((float)bgra[(size_t)i * 4 + 2] / 255.f) + b;
        return true;
    }
    mutable int calls_ = 0;
    int fail_at_ = -1;  // the n-th call fails (1-based)

private:
    bool jitter_, ready_;
};

// The ground truth as the network's answer: near-ness 1 / Z of a scene frame, laid out the way the backend lays the grid out.
class OracleNet final : public mrd::DepthNet {
public:
    OracleNet(const depthscene::Frame& f, int aspect) : f_(f), aspect_(aspect) {}
    const char* Name() const override { return "oracle"; }
    bool Ready() const override { return true; }
    const char* Status() const override { return ""; }
    bool Predict(const std::uint8_t*, float* out) const override {
        const mrd::NetLayout lay = mrd::NetLayoutFor(f_.W, f_.H, aspect_);
        for (int Y = 0; Y < mrd::kNetH; ++Y)
            for (int X = 0; X < mrd::kNetW; ++X) {
                int i = (int)std::floor(((float)X + 0.5f - lay.ox) / lay.sx), j = (int)std::floor(((float)Y + 0.5f - lay.oy) / lay.sy);
                i = std::min(std::max(i, 0), f_.W - 1);
                j = std::min(std::max(j, 0), f_.H - 1);
                out[(size_t)Y * mrd::kNetW + X] = 1.f / f_.z[(size_t)j * f_.W + i];
            }
        return true;
    }

private:
    const depthscene::Frame& f_;
    int aspect_;
};

std::vector<float> NeuralMap(const std::vector<std::vector<mrd::Px8>>& fr, int W, int H, int cur, const mrd::DepthNet* net,
                             const mrd::NeuralOptions& opt = mrd::NeuralOptions(), mrd::DepthWork* keep = nullptr) {
    const mrd::NeuralDepthBackend be(net, opt);
    return DepthMap(fr, W, H, cur, keep, 1.f, &be);
}

}  // namespace

void TestDepthNeural() {
    using mrd::kNetH;
    using mrd::kNetW;

    // ---- layout: fit keeps the aspect and centres the grid, stretch fills the input.
    {
        const mrd::NetLayout f = mrd::NetLayoutFor(480, 270, mrd::kNetFit), s = mrd::NetLayoutFor(480, 270, mrd::kNetStretch);
        CHECK_NEAR(f.sx, 518.f / 480.f, 1e-6);
        CHECK(f.sx == f.sy);
        CHECK_NEAR(f.ox, 0.f, 1e-4);
        CHECK_NEAR(f.oy, 0.5f * (392.f - 270.f * 518.f / 480.f), 1e-3);
        CHECK(s.ox == 0.f && s.oy == 0.f);
        CHECK_NEAR(s.sx, 518.f / 480.f, 1e-6);
        CHECK_NEAR(s.sy, 392.f / 270.f, 1e-6);
        const mrd::NetLayout p = mrd::NetLayoutFor(270, 480, mrd::kNetFit);  // portrait: pillarbox
        CHECK_NEAR(p.sx, 392.f / 480.f, 1e-6);
        CHECK(p.ox > 100.f && std::fabs(p.oy) < 1e-3f);
        const mrd::NetLayout t = mrd::NetLayoutFor(1, 1, mrd::kNetFit);       // degenerate grids stay finite
        CHECK(std::isfinite(t.sx) && std::isfinite(t.ox) && t.sx > 0.f);
        const mrd::NetLayout z = mrd::NetLayoutFor(0, 0, mrd::kNetStretch);
        CHECK(std::isfinite(z.sx) && z.sx > 0.f);
    }

    // ---- the bars: repeat the edge cells, or mirror the picture across its edge; kNetFitAuto mirrors the bars of a portrait
    // picture (left / right) and repeats those of a landscape one (above / below). The picture itself is the same in all.
    {
        auto net_px = [](const std::vector<std::uint8_t>& in, int X, int Y) { return in[((size_t)Y * kNetW + X) * 4 + 2]; };  // the red byte (BGRA)
        // a portrait grid whose red channel counts the columns (0..269 -> 0 .. 1), a landscape one's counts the rows
        for (const int aspect : {(int)mrd::kNetFit, (int)mrd::kNetFitMirror, (int)mrd::kNetFitAuto}) {
            const int wc = 270, hc = 480;
            std::vector<PxF> cells((size_t)wc * hc);
            for (int j = 0; j < hc; ++j)
                for (int i = 0; i < wc; ++i) cells[(size_t)j * wc + i] = PxF{1.f, (float)i / (float)(wc - 1), 0.f, 0.f};
            const mrd::NetLayout lay = mrd::NetLayoutFor(wc, hc, aspect);
            CHECK(lay.mirror_x == (aspect != mrd::kNetFit) && lay.mirror_y == (aspect == mrd::kNetFitMirror));
            std::vector<std::uint8_t> in((size_t)kNetW * kNetH * 4);
            mrd::NetPack(cells.data(), wc, hc, lay, in.data());
            const int x0 = (int)std::ceil(lay.ox + 1.f);                   // the first column well inside the picture
            const int inside = net_px(in, x0, 200);
            const int bar = net_px(in, (int)lay.ox - 8, 200);              // 8 net px into the left bar
            if (aspect == mrd::kNetFit) {
                CHECK(bar < 4);                                            // repeated edge cell: the first column's value (0)
            } else {
                // mirrored: 8 net px past the edge shows what is 8 net px inside it (the same cell, give or take the resampling)
                const int mirrored = net_px(in, (int)lay.ox + 7, 200);
                CHECK(std::abs(bar - mirrored) <= 3);
                CHECK(bar > 0 && inside >= 0);
            }
        }
        // a landscape grid: the bars are above / below; auto repeats them, mirror mirrors them
        for (const int aspect : {(int)mrd::kNetFit, (int)mrd::kNetFitMirror, (int)mrd::kNetFitAuto}) {
            const int wc = 480, hc = 270;
            std::vector<PxF> cells((size_t)wc * hc);
            for (int j = 0; j < hc; ++j)
                for (int i = 0; i < wc; ++i) cells[(size_t)j * wc + i] = PxF{1.f, (float)j / (float)(hc - 1), 0.f, 0.f};
            const mrd::NetLayout lay = mrd::NetLayoutFor(wc, hc, aspect);
            CHECK(lay.mirror_x == (aspect == mrd::kNetFitMirror) && lay.mirror_y == (aspect == mrd::kNetFitMirror));  // (no side bars here)
            std::vector<std::uint8_t> in((size_t)kNetW * kNetH * 4);
            mrd::NetPack(cells.data(), wc, hc, lay, in.data());
            const int bar = net_px(in, 200, (int)lay.oy - 8);
            if (aspect == mrd::kNetFitMirror) CHECK(std::abs(bar - (int)net_px(in, 200, (int)lay.oy + 7)) <= 3);
            else CHECK(bar < 4);                                           // repeated: the top row's value
        }
        // a square grid and the degenerate ones: no bars to speak of, everything stays finite
        for (const std::pair<int, int> sz : {std::pair<int, int>{200, 200}, {1, 1}, {1, 7}, {7, 1}}) {
            const mrd::NetLayout lay = mrd::NetLayoutFor(sz.first, sz.second, mrd::kNetFitAuto);
            std::vector<PxF> cells((size_t)sz.first * sz.second, PxF{1.f, 0.4f, 0.2f, 0.7f});
            std::vector<std::uint8_t> in((size_t)kNetW * kNetH * 4);
            mrd::NetPack(cells.data(), sz.first, sz.second, lay, in.data());
            CHECK(std::isfinite(lay.sx) && in[2] > 90 && in[2] < 115);  // the red byte: 0.4 of 255 = 102
        }
    }

    // ---- pack then unpack through an identity network returns the picture (smooth content: bilinear both ways).
    {
        const FakeNet id;
        for (const int aspect : {(int)mrd::kNetFit, (int)mrd::kNetFitMirror, (int)mrd::kNetFitAuto, (int)mrd::kNetStretch}) {
            for (const std::pair<int, int> sz : {std::pair<int, int>{480, 270}, {270, 480}, {200, 200}, {37, 23}, {3, 5}, {1, 1}}) {
                const int wc = sz.first, hc = sz.second;
                std::vector<PxF> cells((size_t)wc * hc);
                for (int j = 0; j < hc; ++j)
                    for (int i = 0; i < wc; ++i) {
                        const float v = 0.2f + 0.6f * (0.5f * (float)i / (float)std::max(wc - 1, 1) + 0.5f * (float)j / (float)std::max(hc - 1, 1));
                        cells[(size_t)j * wc + i] = PxF{1.f, v, 0.f, 0.f};
                    }
                const mrd::NetLayout lay = mrd::NetLayoutFor(wc, hc, aspect);
                std::vector<std::uint8_t> in((size_t)kNetW * kNetH * 4);
                std::vector<float> d((size_t)kNetW * kNetH), back((size_t)wc * hc);
                mrd::NetPack(cells.data(), wc, hc, lay, in.data());
                CHECK(id.Predict(in.data(), d.data()));
                mrd::NetUnpack(d.data(), wc, hc, lay, back.data());
                float worst = 0.f;
                for (size_t q = 0; q < back.size(); ++q) worst = std::max(worst, std::fabs(back[q] - cells[q].red));
                CHECK(worst < 0.02f);  // 8-bit quantization + two bilinear resamples of a gradient
            }
        }
    }

    // ---- pack: transparent cells show mid-gray, partly transparent ones blend toward it; green and blue land in their bytes.
    {
        std::vector<PxF> cells(4, PxF{0.f, 1.f, 1.f, 1.f});
        cells[1] = PxF{0.5f, 1.f, 0.f, 0.f};
        cells[2] = PxF{1.f, 0.f, 1.f, 0.f};
        cells[3] = PxF{1.f, 0.f, 0.f, 1.f};
        std::vector<std::uint8_t> in((size_t)kNetW * kNetH * 4);
        mrd::NetPack(cells.data(), 2, 2, mrd::NetLayoutFor(2, 2, mrd::kNetStretch), in.data());
        auto px = [&](int X, int Y) { return &in[((size_t)Y * kNetW + X) * 4]; };
        const std::uint8_t* tl = px(2, 2);                   // cell 0: transparent
        CHECK(tl[0] == 128 && tl[1] == 128 && tl[2] == 128 && tl[3] == 255);
        const std::uint8_t* tr = px(kNetW - 3, 2);           // cell 1: red at alpha 0.5 over gray: R = 0.5 + 0.25
        CHECK(tr[2] > 190 && tr[2] < 194 && tr[0] > 62 && tr[0] < 66);
        const std::uint8_t* bl = px(2, kNetH - 3);           // cell 2: green (BGRA: G is byte 1)
        CHECK(bl[1] == 255 && bl[0] == 0 && bl[2] == 0);
        const std::uint8_t* br = px(kNetW - 3, kNetH - 3);   // cell 3: blue (byte 0)
        CHECK(br[0] == 255 && br[1] == 0 && br[2] == 0);
    }

    // ---- the robust range.
    {
        std::vector<float> v(10000);
        for (size_t i = 0; i < v.size(); ++i) v[i] = (float)i / 9999.f;
        const mrd::NetRange r = mrd::NetRangeOf(v.data(), nullptr, v.size(), 0.01f, 0.99f);
        CHECK_NEAR(r.lo, 0.01, 2e-3);
        CHECK_NEAR(r.hi, 0.99, 2e-3);
        CHECK_NEAR(mrd::NetNormalize(0.5f, r), 0.5, 2e-3);
        CHECK(mrd::NetNormalize(-1.f, r) == 0.f && mrd::NetNormalize(2.f, r) == 1.f);
        // two outliers do not set the range (min / max would)
        v[0] = -100.f;
        v[1] = 100.f;
        const mrd::NetRange o = mrd::NetRangeOf(v.data(), nullptr, v.size(), 0.01f, 0.99f);
        CHECK_NEAR(o.lo, 0.01, 3e-3);  // 2 of 10000 values removed: the quantiles move by 2e-4, not by the outliers
        CHECK_NEAR(o.hi, 0.99, 3e-3);
        const mrd::NetRange mm = mrd::NetRangeOf(v.data(), nullptr, v.size(), 0.f, 1.f);
        CHECK_NEAR(mm.lo, -100.0, 1e-3);
        CHECK_NEAR(mm.hi, 100.0, 1e-3);
        // only the included cells count; a NaN is ignored; a flat or empty population is degenerate (0.5)
        std::vector<std::uint8_t> inc(v.size(), 0);
        for (size_t i = 5000; i < 6000; ++i) inc[i] = 1;
        v[5500] = std::nanf("");
        const mrd::NetRange part = mrd::NetRangeOf(v.data(), inc.data(), v.size(), 0.f, 1.f);
        CHECK(part.lo >= 5000.f / 9999.f - 1e-4f && part.hi <= 6000.f / 9999.f + 1e-4f);
        std::vector<float> flat(100, 0.3f);
        const mrd::NetRange fr = mrd::NetRangeOf(flat.data(), nullptr, flat.size(), 0.01f, 0.99f);
        CHECK(mrd::NetNormalize(0.3f, fr) == 0.5f);
        const mrd::NetRange none = mrd::NetRangeOf(flat.data(), inc.data(), 100, 0.01f, 0.99f);
        CHECK(none.lo == 0.f && none.hi == 1.f);
    }

    // ---- the temporal gate is the temporal stage's weight.
    {
        PxF c0{1.f, 0.5f, 0.4f, 0.3f}, c1{1.f, 0.6f, 0.4f, 0.3f};
        const float g = mrd::DepthTemporalGate(c1, c0, 0.08f);
        CHECK_NEAR(g, std::exp(-0.01f / (2.f * 0.08f * 0.08f)), 1e-6);
        CHECK(mrd::DepthTemporalGate(c0, c0, 0.08f) == 1.f);
        const PxF* A[2] = {&c0, &c1};
        mrd::DepthStat s0{0.f, 0.f, 0.f, 0.f}, s1{0.f, 0.f, 0.f, 0.f};
        const mrd::DepthStat* B[2] = {&s0, &s1};
        const float tw[2] = {1.f, 0.5f};
        PxF o;
        mrd::DepthStat os;
        mrd::DepthTemporalCell(A, B, tw, 2, 0, 0.08f, 0, &o, &os);
        CHECK_NEAR(o.red, (1.f * 0.5f + 0.5f * g * 0.6f) / (1.f + 0.5f * g), 1e-6);
    }

    // The scene used below: the synthetic ground-truth scene at 480 x 270 (one cell per pixel).
    const int W = 480, H = 270;
    const depthscene::Spec spec = depthscene::DefaultSpec(W, H);
    depthscene::Frame sc;
    depthscene::Render(spec, 0.f, &sc);
    const std::vector<mrd::Px8> p0 = depthscene::ToPx8(sc, 0.01f, 7u, 1.f);
    auto spearman = [&](const std::vector<float>& m, bool nonsky) {
        std::vector<float> a, b;
        for (size_t i = 0; i < m.size(); ++i) {
            if (nonsky && sc.z[i] >= 9999.f) continue;
            a.push_back(m[i]);
            b.push_back(1.f / sc.z[i]);
        }
        return depthscene::Spearman(a, b);
    };

    // ---- the whole path (pack, predict, unpack, normalize, guided upsampling) with the ground truth as the network: the map
    // is the truth, not shifted or transposed or mirrored by the layout.
    for (const int aspect : {(int)mrd::kNetFit, (int)mrd::kNetStretch}) {
        const OracleNet oracle(sc, aspect);
        mrd::NeuralOptions opt;
        opt.aspect = aspect;
        mrd::DepthWork w;
        const std::vector<float> m = NeuralMap({p0}, W, H, 0, &oracle, opt, &w);
        CHECK(w.estimator == 1);
        CHECK(spearman(m, false) > 0.985);
        CHECK(spearman(m, true) > 0.97);
    }

    // ---- a real-shaped fake (the picture's red channel) through the full path stays in range and is deterministic.
    {
        const FakeNet net;
        mrd::DepthWork w;
        const std::vector<float> a = NeuralMap({p0}, W, H, 0, &net, mrd::NeuralOptions(), &w), b = NeuralMap({p0}, W, H, 0, &net);
        CHECK(a == b);
        bool bounded = true;
        for (float v : a) bounded = bounded && v >= 0.f && v <= 1.f;
        CHECK(bounded);
        CHECK(w.estimator == 1);
    }

    // ---- the network's per-picture scale and shift cancel: a jittering network and a steady one give the same map.
    {
        const FakeNet steady(false), jitter(true);
        const std::vector<float> a = NeuralMap({p0}, W, H, 0, &steady), b = NeuralMap({p0}, W, H, 0, &jitter);
        double d = 0;
        for (size_t i = 0; i < a.size(); ++i) d += std::fabs(a[i] - b[i]);
        CHECK(d / (double)a.size() < 2e-3);
    }

    // ---- window: one prediction per present frame; a weight-0 frame is not predicted; the stabilized mode predicts once.
    {
        std::vector<mrd::Px8> p1 = p0, p2 = p0;
        const FakeNet net;
        NeuralMap({p1, p0, p2}, W, H, 1, &net);
        CHECK(net.calls_ == 3);
        const FakeNet one;
        mrd::NeuralOptions stab;
        stab.per_frame = 0;
        NeuralMap({p1, p0, p2}, W, H, 1, &one, stab);
        CHECK(one.calls_ == 1);
        // an absent neighbour (weight 0): not predicted
        const FakeNet two;
        mrd::DepthWork w;
        std::vector<mrd::ConstView<mrd::Px8>> v(3);
        v[1] = {p0.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::Px8))};
        mrd::DepthArgs a;
        a.lw = (float)W;
        a.lh = (float)H;
        a.n = 3;
        a.cur = 1;
        a.tw[0] = 0.f;
        a.tw[1] = 1.f;
        a.tw[2] = 0.f;
        const mrd::NeuralDepthBackend be(&two);
        mrd::DepthAnalyze(v.data(), a, w, &be);
        CHECK(two.calls_ == 1 && w.estimator == 1);
    }

    // ---- a neighbouring frame that fails is left out; the centre frame failing, or no model, runs the classical estimator.
    {
        std::vector<mrd::Px8> p1 = p0;
        const std::vector<float> classical = DepthMap({p0}, W, H, 0);
        FakeNet nb;
        nb.fail_at_ = 1;  // frames predict in order 0, 1 (centre), 2: the first (a neighbour) fails
        mrd::DepthWork w;
        NeuralMap({p1, p0, p1}, W, H, 1, &nb, mrd::NeuralOptions(), &w);
        CHECK(w.estimator == 1);
        FakeNet centre;
        centre.fail_at_ = 2;
        mrd::DepthWork w2;
        const std::vector<float> c = NeuralMap({p1, p0, p1}, W, H, 1, &centre, mrd::NeuralOptions(), &w2);
        CHECK(w2.estimator == 2);
        const FakeNet missing(false, false);
        mrd::DepthWork w3;
        const std::vector<float> m = NeuralMap({p0}, W, H, 0, &missing, mrd::NeuralOptions(), &w3);
        CHECK(w3.estimator == 2 && missing.calls_ == 0);
        CHECK(m == classical);  // the same map as the classical estimator on the same window
        (void)c;
        mrd::DepthWork w4;
        const mrd::NeuralDepthBackend nonet(nullptr);
        DepthMap({p0}, W, H, 0, &w4, 1.f, &nonet);
        CHECK(w4.estimator == 2);
    }

    // ---- the temporal gate: where a neighbouring frame shows something else (a moving object), its prediction is not used.
    {
        const int w2 = 64, h2 = 48;
        auto frame = [&](bool patch) {
            std::vector<mrd::Px8> f((size_t)w2 * h2);
            for (int y = 0; y < h2; ++y)
                for (int x = 0; x < w2; ++x) {
                    int v = 60 + (x * 120) / w2;
                    if (patch && x >= 20 && x < 40 && y >= 12 && y < 36) v = 250 - (x - 20) * 4;
                    f[(size_t)y * w2 + x] = mrd::Px8{255, (uint8_t)v, (uint8_t)v, (uint8_t)v};
                }
            return f;
        };
        const std::vector<mrd::Px8> base = frame(false), moved = frame(true);
        const FakeNet net;
        mrd::DepthWork wa, wb;
        NeuralMap({moved, base, moved}, w2, h2, 1, &net, mrd::NeuralOptions(), &wa);
        NeuralMap({base}, w2, h2, 0, &net, mrd::NeuralOptions(), &wb);
        double worst = 0;
        for (int y = 14; y < 34; ++y)
            for (int x = 22; x < 38; ++x) worst = std::max(worst, (double)std::fabs(wa.near[(size_t)y * wa.grid.wc + x] - wb.near[(size_t)y * wb.grid.wc + x]));
        CHECK(worst < 0.02);  // the centre frame alone, not pulled toward the neighbours' bright patch
    }

    // ---- transparent cells set no range: only the opaque half of the layer decides it.
    {
        const int w2 = 64, h2 = 48;
        std::vector<mrd::Px8> f((size_t)w2 * h2);
        for (int y = 0; y < h2; ++y)
            for (int x = 0; x < w2; ++x)
                f[(size_t)y * w2 + x] = x < 32 ? mrd::Px8{255, (uint8_t)(150 + x * 3), 0, 0} : mrd::Px8{0, 0, 0, 0};
        const FakeNet net;
        mrd::DepthWork w;
        NeuralMap({f}, w2, h2, 0, &net, mrd::NeuralOptions(), &w);
        float lo = 1.f, hi = 0.f;
        for (int y = 0; y < h2; ++y)
            for (int x = 0; x < 28; ++x) {
                lo = std::min(lo, w.near[(size_t)y * w.grid.wc + x]);
                hi = std::max(hi, w.near[(size_t)y * w.grid.wc + x]);
            }
        CHECK(lo < 0.1f && hi > 0.9f);  // the opaque ramp uses the whole 0..1 (gray 0.5 on the transparent half is outside it)
    }

    // ---- degenerate layers go through without NaN: 1 x 1, a flat frame, fully transparent, a window longer than the engine's.
    {
        const FakeNet net;
        auto bounded = [](const std::vector<float>& m) {
            for (float v : m)
                if (!(v >= 0.f && v <= 1.f)) return false;
            return true;
        };
        for (const mrd::Px8 px : {mrd::Px8{255, 0, 0, 0}, mrd::Px8{0, 0, 0, 0}, mrd::Px8{255, 255, 255, 255}}) {
            for (const int sz : {1, 2, 5, 17}) {
                std::vector<mrd::Px8> f((size_t)sz * (sz + 3), px);
                CHECK(bounded(NeuralMap({f}, sz, sz + 3, 0, &net)));
                CHECK(bounded(NeuralMap({f, f, f}, sz, sz + 3, 1, &net)));
            }
        }
    }
}

void TestZDefocusEstimated() {
    const int W = 320, H = 180;
    depthscene::Spec sp = depthscene::DefaultSpec(W, H);
    sp.boxes.clear();
    depthscene::Frame fr;
    depthscene::Render(sp, 0.f, &fr);
    const std::vector<PxF> src = depthscene::ToPxF(fr, 0.005f, 7, 1.f);
    const mrd::ConstView<PxF> sv{src.data(), W, H, (std::ptrdiff_t)(W * sizeof(PxF))};
    mrd::DepthArgs da;
    da.lw = (float)W;
    da.lh = (float)H;
    da.near_is_white = 0;  // far = white, as the effect reads it with Depth Is = Black Is Near
    std::vector<PxF> plane((size_t)W * H), out((size_t)W * H);
    mrd::DepthRender(&sv, da, mrd::View<PxF>{plane.data(), W, H, (std::ptrdiff_t)(W * sizeof(PxF))});
    mrd::ReliefArgs a;
    a.mode = 15;
    a.r = 0;
    a.wx = a.wy = 0.f;
    a.depth_invert = 0;
    a.zfocus = 0.5f;
    a.zdof = 0.05f;
    a.zrange = 0.4f;
    a.zmax = 12.f;
    a.bd = 14;
    a.samples = 48;
    a.zshow = 1;
    a.zkind = 3;
    a.zblades = 6;
    a.zgamma = 2.2f;
    a.has_bumps = 1;
    mrd::ReliefRender(sv, mrd::ConstView<PxF>{plane.data(), W, H, (std::ptrdiff_t)(W * sizeof(PxF))},
                      mrd::View<PxF>{out.data(), W, H, (std::ptrdiff_t)(W * sizeof(PxF))}, a);
    // gradient energy of the output relative to the source by plane value: in focus (|d - 0.5| < 0.05), near (d < 0.25)
    double eo[3] = {0, 0, 0}, es[3] = {0, 0, 0};
    for (int y = 1; y < H - 1; ++y)
        for (int x = 1; x < W - 1; ++x) {
            if (fr.z[(size_t)y * W + x] > 1e3f) continue;  // ground only
            const float d = plane[(size_t)y * W + x].red;
            const int cls = std::fabs(d - 0.5f) < 0.05f ? 0 : (d < 0.25f ? 1 : (d > 0.8f ? 2 : -1));
            if (cls < 0) continue;
            es[cls] += std::fabs(src[(size_t)y * W + x + 1].green - src[(size_t)y * W + x - 1].green);
            eo[cls] += std::fabs(out[(size_t)y * W + x + 1].green - out[(size_t)y * W + x - 1].green);
        }
    std::printf("  z defocus estimated: gradient kept in focus %.2f, near %.2f, far %.2f\n", eo[0] / std::max(es[0], 1e-9),
                eo[1] / std::max(es[1], 1e-9), eo[2] / std::max(es[2], 1e-9));
    CHECK(es[0] > 1.0 && es[1] > 1.0);
    CHECK(eo[0] / es[0] > 0.8);   // the in-focus band is not touched
    CHECK(eo[1] / es[1] < 0.55);  // the near foreground is blurred
    CHECK(eo[1] / es[1] < 0.7 * eo[0] / es[0]);
}

// MRD Z Defocus, Depth Smooth at the frame's edges (the red ring of the in-host report: Depth Source = Estimated, Depth
// Smooth 50, Focus Depth 45, Show = In Focus Zone). The depth plane is the layer's own pixels and the engine reads
// nothing outside them, so a smoothing that counts the outside as depth 0 pulls the plane toward 0 across the border:
// a far plane (depth above the focus) crosses the focus value on its way down, and a ring along the border comes into
// focus. ReliefArgs as effects/z_defocus/render.cpp Decode builds them (disc iris), plane = an opaque gray depth.
mrd::ReliefArgs ZDefocusPlaneArgs(float sigma, int show, bool extend) {
    mrd::ReliefArgs a;
    a.mode = 15;
    a.r = (int)std::ceil(3.f * sigma);
    a.wx = a.wy = 2.f * sigma;
    a.depth_invert = 0;
    a.zfocus = 0.45f;
    a.zdof = 0.05f;   // half width
    a.zrange = 0.5f;
    a.zmax = 12.f;
    a.bd = 14;
    a.samples = 16;
    a.zshow = show;
    a.ink[0] = 1.f;
    a.ink[1] = 0.2f;
    a.ink[2] = 0.2f;
    a.zkind = 2;
    a.has_bumps = 1;
    a.plane_hold = extend ? 1 : 0;
    return a;
}

// The CoC map (Show = Blur Amount, R / Max Blur) and the in-focus-zone pixel count (Show = In Focus Zone).
struct ZEdgeProbe {
    float lo = 1e9f, hi = -1e9f;
    int tinted = 0;
};

ZEdgeProbe ProbeZDefocusEdges(const ImageF& src, const ImageF& plane, float sigma, bool extend) {
    ZEdgeProbe p;
    ImageF out(src.w, src.h);
    mrd::ReliefRender(src.cview(), plane.cview(), out.view(), ZDefocusPlaneArgs(sigma, 2, extend));
    for (int y = 0; y < src.h; ++y)
        for (int x = 0; x < src.w; ++x) {
            p.lo = std::min(p.lo, out.at(x, y).red);
            p.hi = std::max(p.hi, out.at(x, y).red);
        }
    mrd::ReliefRender(src.cview(), plane.cview(), out.view(), ZDefocusPlaneArgs(sigma, 3, extend));
    for (int y = 0; y < src.h; ++y)
        for (int x = 0; x < src.w; ++x)
            if (std::fabs(out.at(x, y).green - src.at(x, y).green) > 1e-4f) ++p.tinted;
    return p;
}

void TestZDefocusDepthSmoothEdges() {
    const int W = 200, H = 120;
    ImageF src(W, H), flat(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float v = 0.3f + 0.4f * (float)((x / 3 + y / 3) & 1);
            src.at(x, y) = PxF{1.f, v, v, v};
            flat.at(x, y) = PxF{1.f, 0.7f, 0.7f, 0.7f};  // far, well past the focus band (0.45 +- 0.05)
        }
    // (1) A flat far plane: R = zmax (0.7 - 0.45 - 0.05) / 0.5 = 0.4 zmax everywhere, smoothed or not, to the last pixel.
    const ZEdgeProbe none = ProbeZDefocusEdges(src, flat, 0.f, true);
    const ZEdgeProbe ring = ProbeZDefocusEdges(src, flat, 20.f, false);
    const ZEdgeProbe fix = ProbeZDefocusEdges(src, flat, 20.f, true);
    std::printf("  z defocus depth smooth on a flat far plane (CoC / Max Blur, in-focus pixels): none %.4f..%.4f / %d, "
                "classic edges %.4f..%.4f / %d, extended edges %.4f..%.4f / %d\n",
                none.lo, none.hi, none.tinted, ring.lo, ring.hi, ring.tinted, fix.lo, fix.hi, fix.tinted);
    CHECK_NEAR(none.lo, 0.4f, 1e-4);
    CHECK_NEAR(none.hi, 0.4f, 1e-4);
    CHECK(none.tinted == 0);
    CHECK_NEAR(fix.lo, 0.4f, 1e-4);   // extended edges: smoothing a flat plane leaves it flat all the way to the border
    CHECK_NEAR(fix.hi, 0.4f, 1e-4);
    CHECK(fix.tinted == 0);
    // The classic path (Depth layer / Layer Brightness without the option) keeps its output: the plane fades to 0 over
    // 3 sigma past the border, crossing the focus band — a ring comes into focus (never silently changed, WORKFLOW rule 4).
    CHECK(ring.lo < 0.05f);
    CHECK(ring.tinted > 0);

    // MRD Z Fog (mode 14) reads the depth as the plane's STRAIGHT luma (premultiplied luma over alpha): the fade to 0 across the
    // border divides out, so it has no ring with the classic edges and needs no option.
    {
        ImageF half(W, H), fogged(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) half.at(x, y) = PxF{1.f, 0.5f, 0.5f, 0.5f};
        mrd::ReliefArgs f = ZDefocusPlaneArgs(20.f, 1, false);
        f.mode = 14;
        f.fog_kind = 1;
        f.fog_near = 0.f;
        f.fog_far = 1.f;
        f.fog_amount = 1.f;
        f.ink[0] = f.ink[1] = f.ink[2] = 1.f;
        mrd::ReliefRender(half.cview(), flat.cview(), fogged.view(), f);
        float lo = 1e9f, hi = -1e9f;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                lo = std::min(lo, fogged.at(x, y).red);
                hi = std::max(hi, fogged.at(x, y).red);
            }
        std::printf("  z fog (mode 14) on the same flat plane, classic edges: %.5f..%.5f (0.85 expected)\n", lo, hi);
        CHECK_NEAR(lo, 0.85f, 1e-4);
        CHECK_NEAR(hi, 0.85f, 1e-4);
    }

    // (2) A real estimate (the ground-plane scene of TestZDefocusEstimated, far = white): the smoothed plane equals a
    // Gaussian of the plane with its edge pixels repeated (the CoC map against that reference, to float rounding), and
    // the frame's border band gets no in-focus pixels the unsmoothed plane does not have.
    const int PW = 320, PH = 180;
    depthscene::Spec sp = depthscene::DefaultSpec(PW, PH);
    sp.boxes.clear();
    depthscene::Frame fr;
    depthscene::Render(sp, 0.f, &fr);
    const std::vector<PxF> scene = depthscene::ToPxF(fr, 0.005f, 7, 1.f);
    const mrd::ConstView<PxF> sv{scene.data(), PW, PH, (std::ptrdiff_t)(PW * sizeof(PxF))};
    mrd::DepthArgs da;
    da.lw = (float)PW;
    da.lh = (float)PH;
    da.near_is_white = 0;
    ImageF est(PW, PH), esrc(PW, PH);
    mrd::DepthRender(&sv, da, est.view());
    for (int y = 0; y < PH; ++y)
        for (int x = 0; x < PW; ++x) esrc.at(x, y) = scene[(size_t)y * PW + x];
    const float sigma = 12.f;
    const int r = (int)std::ceil(3.f * sigma);
    std::vector<float> ref((size_t)PW * PH), tmp((size_t)PW * PH);
    for (int y = 0; y < PH; ++y)
        for (int x = 0; x < PW; ++x) ref[(size_t)y * PW + x] = est.at(x, y).red;
    auto pass = [&](const std::vector<float>& in, std::vector<float>& outv, bool horizontal) {
        for (int y = 0; y < PH; ++y)
            for (int x = 0; x < PW; ++x) {
                double s = 0, ws = 0;
                for (int k = -r; k <= r; ++k) {
                    const int xx = horizontal ? std::min(std::max(x + k, 0), PW - 1) : x;
                    const int yy = horizontal ? y : std::min(std::max(y + k, 0), PH - 1);
                    const double w = mrd::GatherBlurWeight(k, 2.f * sigma, 1);
                    s += w * in[(size_t)yy * PW + xx];
                    ws += w;
                }
                outv[(size_t)y * PW + x] = (float)(s / ws);
            }
    };
    pass(ref, tmp, true);
    pass(tmp, ref, false);
    ImageF map(PW, PH), zone(PW, PH), zoneClassic(PW, PH);
    mrd::ReliefRender(esrc.cview(), est.cview(), map.view(), ZDefocusPlaneArgs(sigma, 2, true));
    mrd::ReliefRender(esrc.cview(), est.cview(), zone.view(), ZDefocusPlaneArgs(sigma, 3, true));
    mrd::ReliefRender(esrc.cview(), est.cview(), zoneClassic.view(), ZDefocusPlaneArgs(sigma, 3, false));
    double worst = 0;
    int border = 0, borderRef = 0, borderClassic = 0;
    for (int y = 0; y < PH; ++y)
        for (int x = 0; x < PW; ++x) {
            const float d = ref[(size_t)y * PW + x];
            const float coc = std::min(std::max((std::fabs(d - 0.45f) - 0.05f) / 0.5f, 0.f), 1.f);
            worst = std::max(worst, (double)std::fabs(map.at(x, y).red - coc));
            if (x < 8 || y < 8 || x >= PW - 8 || y >= PH - 8) {
                border += std::fabs(zone.at(x, y).green - esrc.at(x, y).green) > 1e-4f;
                borderClassic += std::fabs(zoneClassic.at(x, y).green - esrc.at(x, y).green) > 1e-4f;
                borderRef += 12.f * coc < 0.5f;  // Show = In Focus Zone tints where R < 0.5 px
            }
        }
    std::printf("  z defocus depth smooth on the estimated plane: CoC map vs the edge-repeated Gaussian max |diff| %.2e; in-focus "
                "pixels in the 8 px border band: %d extended edges (reference %d), %d classic edges\n", worst, border, borderRef,
                borderClassic);
    CHECK(worst < 2e-3);
    CHECK(std::abs(border - borderRef) <= 4);
    CHECK(borderClassic > border);  // the classic edges' ring is on this plane too
}

// aegl/ui_rules.h: the manifest's `enabled_when` evaluation (what greys a param out in the Effect Controls window), with the
// AE-free header only. The masks are what tools/gen.py emits (tests/test_gen_rules.py checks that side).
void TestUiRules() {
    using aegl::UiRule;
    // MRD Z Defocus's rule: enabled while Depth Source (param 14, 1-based popup) is 1 or 2 (mask bits 1 and 2).
    const UiRule depth{1, 1, {{14, 0x6u}}};
    int value[16] = {};
    auto of = [&](int idx) { return value[idx]; };
    for (int v = 1; v <= 3; ++v) {
        value[14] = v;
        CHECK(aegl::UiRuleEnabled(depth, of) == (v != 3));
    }
    value[14] = 0;   // a popup value outside the mask
    CHECK(!aegl::UiRuleEnabled(depth, of));
    value[14] = 32;  // past the mask's range: never enabled
    CHECK(!aegl::UiRuleEnabled(depth, of));
    value[14] = -1;  // unreadable: never greys a param out
    CHECK(aegl::UiRuleEnabled(depth, of));
    // All conditions must hold: a checkbox (param 2) that must be on AND a popup (param 3) that must be 2.
    const UiRule both{5, 2, {{2, 0x2u}, {3, 0x4u}}};
    for (int c = 0; c <= 1; ++c)
        for (int p = 1; p <= 3; ++p) {
            value[2] = c;
            value[3] = p;
            CHECK(aegl::UiRuleEnabled(both, of) == (c == 1 && p == 2));
        }
    value[2] = -1;  // an unreadable condition is skipped, the other still decides
    value[3] = 1;
    CHECK(!aegl::UiRuleEnabled(both, of));
    value[3] = 2;
    CHECK(aegl::UiRuleEnabled(both, of));
    // No conditions (n = 0) and a corrupt count: enabled / clamped, never reading past the table.
    CHECK(aegl::UiRuleEnabled(UiRule{1, 0, {}}, of));
    value[2] = 0;
    CHECK(aegl::UiRuleEnabled(UiRule{1, 100, {{2, 1u}, {2, 1u}, {2, 1u}, {2, 1u}}}, of));  // n clamps to kMaxUiConds
    // The highest value a mask holds.
    const UiRule top{1, 1, {{4, 0x80000000u}}};
    value[4] = aegl::kMaxUiValue;
    CHECK(aegl::UiRuleEnabled(top, of));
    value[4] = aegl::kMaxUiValue - 1;
    CHECK(!aegl::UiRuleEnabled(top, of));
}

int main() {
    TestUiRules();
    TestTraitsRoundtrip();
    TestSupportRadius();
    TestZeroWidthIsCopy();
    TestConstantPreserved();
    TestImpulseSymmetricNormalized();
    TestTransparentEdgesDarken();
    TestSeparabilityAgainst2D();
    TestOffsetWindowEqualsCrop();
    Test16bpcWhiteStable();
    TestRepeatSpreadsAndFades();
    TestSharpenIdentityAndConstant();
    TestSharpenOvershootsAtEdge();
    TestSharpenWindowEqualsCrop();
    TestThreshold();
    TestColorTune();
    TestGlow();
    TestDropShadow();
    TestVignette();
    TestFilmGrain();
    TestRadialGradient();
    TestMosaic();
    TestEdgeTrace();
    TestTransitions();
    TestWipeEdge();
    TestNoiseExpansion();
    TestHoldFrameFootprint();
    TestTransitionsX();
    TestWarpEngine();
    TestWarpsB();
    TestKaleido();
    TestColorOps();
    TestTextures();
    TestGather();
    TestChanBlur();
    TestGlowFx();
    TestStabilize();
    TestStabilizeTurn();
    TestStabilizeEngineSplit();
    TestStabBandSolver();
    TestStabSolve();
    TestStabCache();
    TestStabAnalysisRange();
    TestStabSignature();
    TestStabAnalysis();
    TestStabilizeInfo();
    TestStabilizePreset();
    TestColorSpace();
    TestTimeHoldEvery();
    TestHotspotsOp();
    TestFeedbackDistortions();
    TestFlow();
    TestDiffuseOp();
    TestLooks();
    TestNightSky();
    TestZComp();
    TestHotspot();
    TestZapFan();
    TestFreeLens();
    TestInfill();
    TestCellAvg();
    TestRelief();
    TestBlend();
    TestMotion();
    TestPixelSort();
    TestStoneAndFields();
    TestConvolve();
    TestTimeOps();
    TestTimeGain();
    TestShuffleIndex();
    TestLight3D();
    TestGradStops();
    TestGradStopsEngine();
    TestGradBar();

    TestDepth();
    TestDepthNeural();
    TestZDefocusEstimated();
    TestZDefocusDepthSmoothEdges();

    std::printf("%s — %d checks, %d failures\n", g_fails ? "FAILED" : "PASSED", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
