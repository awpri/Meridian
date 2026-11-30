// analysis_stabilize — the Analyze / Reset Analysis buttons of MRD Stabilize, end to end on the mock host
// (tests/host/mock_host.*), through the BUILT plug-in's real EffectMain (host/fx_loader.cpp): the hidden analysis param and
// its arbitrary-data callbacks, the button routing (USER_CHANGED_PARAM), the layer checkouts the analysis makes, the status
// line (UPDATE_PARAMS_UI), PreRender's read of the value the RENDER project holds, Analyzed against Live on the CPU and on
// Metal, the signature gate, staleness, ranges, failures and cancel. macOS only (the mock host's GPU worlds are Metal).
//
// The model of the host's parameter store is as strict as the SDK lets it be (see MockHost::PressButton): a UI selector gets
// a working copy and the project adopts exactly what the effect flagged PF_ChangeFlag_CHANGED_VALUE; a resized handle is a
// new handle. What a mock cannot show is how After Effects itself behaves (whether it hands a selector the resized handle
// back the way this model does, undo / redo of the stored analysis, saving and reloading a project, what the progress bar
// looks like, whether USER_CHANGED_PARAM may check the input layer out exactly like this at all): docs/QA_CHECKLIST.md.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "effect_gen.h"
#include "mock_host.h"
#include "mrd/stabanalyze.h"
#include "mrd/stabcache.h"
#include "mrd/stabilize.h"

extern "C" PF_Err EffectMain(PF_Cmd, PF_InData*, PF_OutData*, PF_ParamDef*[], PF_LayerDef*, void*);

using namespace fx_stabilize_gen;
using mrdhost::Clip;
using mrdhost::Depth;
using mrdhost::Image;
using mrdhost::MockHost;
using mrdhost::RenderResult;
using mrdhost::RenderSpec;
using mrdhost::UiResult;

namespace {

int g_checks = 0, g_fail = 0;

#define CHECK(cond)                                                         \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_fail;                                                       \
            std::printf("  FAIL line %d: %s\n", __LINE__, #cond);           \
        }                                                                   \
    } while (0)

constexpr int W = 128, H = 96, N = 24;

// ------------------------------------------------------------------ the shaken clips

// A smooth, distinct texture, sampled at exact positions: any shake of it is exact (no resampling error).
float Tex(float x, float y, int c, int clip) {
    const float p = 1.7f * (float)c + 2.9f * (float)clip;
    float v = 0.5f + 0.22f * std::sin(0.31f * x + 0.17f * y + p) + 0.18f * std::sin(0.13f * x - 0.29f * y + 1.f + p) +
              0.07f * std::sin(0.71f * x + 0.11f * y + 2.f * p) + 0.05f * std::sin(0.43f * x - 0.57f * y + 0.5f * p);
    if (clip != 0)  // another scene: its own coarse layout of light and dark (the signature is a 4 x 4 luma thumbnail)
        v += 0.7f * (x / (float)W - 0.5f) - 0.5f * (y / (float)H - 0.5f);
    return v < 0.f ? 0.f : (v > 1.f ? 1.f : v);
}

struct Shake {
    float tx = 0.f, ty = 0.f;
};

std::vector<Shake> MakeShakes(int n) {
    std::mt19937 rng(7);
    auto uni = [&](float lo, float hi) { return lo + (hi - lo) * (float)(rng() & 0xFFFFFF) / 16777215.f; };
    std::vector<Shake> v((size_t)n);
    for (int t = 0; t < n; ++t) {
        v[(size_t)t].tx = 4.f * std::sin(0.7f * (float)t) + uni(-1.5f, 1.5f);
        v[(size_t)t].ty = 3.f * std::cos(0.5f * (float)t + 1.f) + uni(-1.5f, 1.5f);
    }
    return v;
}

// The frame (w x h render px at 1/den of the layer) shifted by `sh`.
Image MakeImage(int w, int h, int den, const Shake& sh, int clip, int lw = W, int lh = H) {
    Image img(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float u = ((float)x + 0.5f) * (float)den - sh.tx, v = ((float)y + 0.5f) * (float)den - sh.ty;
            float* q = img.at(x, y);
            q[0] = Tex(u * (float)W / (float)lw, v * (float)H / (float)lh, 2, clip);
            q[1] = Tex(u * (float)W / (float)lw, v * (float)H / (float)lh, 1, clip);
            q[2] = Tex(u * (float)W / (float)lw, v * (float)H / (float)lh, 0, clip);
            q[3] = 1.f;
        }
    return img;
}

struct Footage {
    std::vector<Image> full;
    std::vector<Shake> shakes;
    int clip;
    explicit Footage(int n, int clip_id = 0, int lw = W, int lh = H, bool distinct_shakes = false)
        : shakes(MakeShakes(n)), clip(clip_id) {
        (void)distinct_shakes;
        for (int t = 0; t < n; ++t) full.push_back(MakeImage(lw, lh, 1, shakes[(size_t)t], clip, lw, lh));
    }
    // The clip as the host serves it. Frames in `holes` have no pixels.
    Clip ClipAt(std::vector<int> holes = {}) const {
        Clip c;
        c.frames = (int)full.size();
        const std::vector<Image>* set = &full;
        c.frame = [set, holes](int f) -> const Image* {
            if (std::find(holes.begin(), holes.end(), f) != holes.end()) return nullptr;
            return f >= 0 && f < (int)set->size() ? &(*set)[(size_t)f] : nullptr;
        };
        return c;
    }
};

// ------------------------------------------------------------------ host helpers

std::unique_ptr<MockHost> NewHost(const Footage& fx, Depth ui_depth = Depth::k32, int lw = W, int lh = H) {
    std::unique_ptr<MockHost> h(new MockHost(EffectMain));
    CHECK(h->GlobalSetup() == PF_Err_NONE);
    CHECK(h->ParamsSetup() == PF_Err_NONE);
    h->SetLayerSize(lw, lh);
    h->SetClip(fx.ClipAt());
    h->SetUiDepth(ui_depth);
    return h;
}

void SetParam(MockHost& h, int idx, double v) {
    PF_ParamDef& p = h.MutableParam(idx);
    switch (p.param_type) {
        case PF_Param_FLOAT_SLIDER: p.u.fs_d.value = v; break;
        case PF_Param_POPUP: p.u.pd.value = (A_long)v; break;
        case PF_Param_CHECKBOX: p.u.bd.value = v != 0.0; break;
        default: break;
    }
}
int Popup(const MockHost& h, int idx) { return (int)h.Param(idx).u.pd.value; }

RenderResult RenderFrame(MockHost& h, const std::vector<Image>& imgs, int f, Depth depth = Depth::k32, bool gpu = false,
                         int ds_den = 1) {
    RenderSpec spec;
    spec.a = &imgs[(size_t)f];
    spec.frame = f;
    spec.depth = depth;
    spec.gpu = gpu;
    spec.ds_den = ds_den;
    spec.request = PF_LRect{0, 0, imgs[(size_t)f].w, imgs[(size_t)f].h};
    return h.Render(spec);
}

struct Diff {
    double max = 0.0;
    bool same = true;  // bit-identical
};
// `margin` pixels of border are left out: where the picture's edge falls is a hard step (Edges: Transparent), so two
// paths a hundredth of a pixel apart can disagree about one border pixel completely.
Diff Compare(const Image& a, const Image& b, int margin = 0) {
    Diff d;
    if (a.w != b.w || a.h != b.h) {
        d.max = 1e9;
        d.same = false;
        return d;
    }
    for (int y = margin; y < a.h - margin; ++y)
        for (int x = margin; x < a.w - margin; ++x)
            for (int c = 0; c < 4; ++c) {
                const float p = a.at(x, y)[c], q = b.at(x, y)[c];
                if (std::memcmp(&p, &q, sizeof p) != 0) d.same = false;
                const double e = std::isnan(p) || std::isnan(q) ? 1e9 : std::fabs((double)p - (double)q);
                d.max = std::max(d.max, e);
            }
    return d;
}

std::vector<uint8_t> ProjectBytes(MockHost& h) {
    std::vector<uint8_t> b;
    CHECK(h.ArbFlatten(kParam_AnalysisData, h.ArbValue(kParam_AnalysisData), &b) == PF_Err_NONE);
    return b;
}

void SetProjectBytes(MockHost& h, const std::vector<uint8_t>& bytes) {
    PF_ArbitraryH a = nullptr;
    CHECK(h.ArbUnflatten(kParam_AnalysisData, bytes.data(), bytes.size(), &a) == PF_Err_NONE && a);
    h.SetArbitrary(kParam_AnalysisData, a);
}

mrd::StabCacheStatus Open(const std::vector<uint8_t>& b, mrd::StabCacheView* v = nullptr) {
    return mrd::StabCacheOpen(b.empty() ? nullptr : b.data(), b.size(), true, v);
}

std::string Status(MockHost& h, int frame) {
    const UiResult r = h.UpdateParamsUi(frame);
    CHECK(r.err == PF_Err_NONE);
    CHECK(r.param_checkouts == 0);  // the status line never checks a layer out (black pixels in UPDATE_PARAMS_UI)
    CHECK(r.checkouts_open == 0);
    return h.ParamName(kParam_AnalysisStatus);
}

UiResult Analyze(MockHost& h, int frame = 3, int den = 1) { return h.PressButton(kParam_Analyze, frame, den); }

bool Has(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }

// The key an analysis of these settings must carry (the render recomputes it).
uint64_t ExpectedKey(int search = 16, int gx = 24, int gy = 16, int subpixel = 1, int lw = W, int lh = H) {
    mrd::StabCacheKeyIn k;
    k.search_range = search;
    k.gx = gx;
    k.gy = gy;
    k.subpixel = subpixel;
    k.layer_w = lw;
    k.layer_h = lh;
    k.time_step = 100;
    k.time_scale = 2400;
    return mrd::StabCacheKey(k);
}

// Pose error of a stored analysis against the true shakes: |(e_i - e_0) - (shake_i - shake_0)| (frame 0 = identity).
double PoseError(const mrd::StabCacheView& v, const std::vector<Shake>& sh, const std::vector<int>& skip = {}) {
    double worst = 0.0;
    for (uint32_t i = 0; i < v.count; ++i) {
        if (std::find(skip.begin(), skip.end(), (int)i + v.first_frame) != skip.end()) continue;  // frames without pixels
        mrd::StabCacheFrame f;
        if (!v.Get((int)i + v.first_frame, &f)) return 1e9;
        const Shake& s0 = sh[(size_t)v.first_frame];
        const Shake& si = sh[(size_t)v.first_frame + i];
        worst = std::max(worst, std::fabs((double)f.ex - (double)(si.tx - s0.tx)));
        worst = std::max(worst, std::fabs((double)f.ey - (double)(si.ty - s0.ty)));
    }
    return worst;
}

// ------------------------------------------------------------------ tests

void TestSetup(const Footage& fx) {
    std::printf("setup / params\n");
    MockHost h(EffectMain);
    CHECK(h.GlobalSetup() == PF_Err_NONE);
    CHECK((h.out_flags() & PF_OutFlag_SEND_UPDATE_PARAMS_UI) != 0);  // the status line is rewritten from UPDATE_PARAMS_UI
    CHECK((h.out_flags2() & PF_OutFlag2_I_MIX_GUID_DEPENDENCIES) != 0);
    CHECK((h.out_flags() & PF_OutFlag_CUSTOM_UI) == 0);              // no custom UI for any of it
    CHECK((h.out_flags() & PF_OutFlag_SEQUENCE_DATA_NEEDS_FLATTENING) == 0 && (h.out_flags2() & PF_OutFlag2_MUTABLE_RENDER_SEQUENCE_DATA_SLOWER) == 0);
    CHECK(h.ParamsSetup() == PF_Err_NONE);
    CHECK(h.NumParams() == kNumParams);
    // Existing params keep their places (new params are appended at the end).
    CHECK(kParam_Smoothing == 1 && kParam_Motion == 10 && kParam_MotionSource == 11);
    CHECK(h.Param(kParam_MotionSource).param_type == PF_Param_POPUP && Popup(h, kParam_MotionSource) == 1);  // Live by default
    CHECK(h.Param(kParam_Analyze).param_type == PF_Param_BUTTON && (h.Param(kParam_Analyze).flags & PF_ParamFlag_SUPERVISE));
    CHECK(h.Param(kParam_ResetAnalysis).param_type == PF_Param_BUTTON && (h.Param(kParam_ResetAnalysis).flags & PF_ParamFlag_SUPERVISE));
    CHECK(h.Param(kParam_AnalysisStatus).param_type == PF_Param_BUTTON && (h.Param(kParam_AnalysisStatus).ui_flags & PF_PUI_DISABLED));
    CHECK(std::string(h.ParamName(kParam_AnalysisStatus)) == "No analysis (Live)");
    const PF_ParamDef& d = h.Param(kParam_AnalysisData);
    CHECK(d.param_type == PF_Param_ARBITRARY_DATA);
    CHECK(d.flags & PF_ParamFlag_CANNOT_TIME_VARY);                   // one value for the layer: no keyframes, no interpolation
    CHECK((d.ui_flags & PF_PUI_NO_ECW_UI) && (d.ui_flags & PF_PUI_INVISIBLE));  // hidden: nothing the user edits
    CHECK(!(d.ui_flags & PF_PUI_CONTROL));
    // The default value is the empty analysis: the 64-byte header alone, not a reservation.
    const std::vector<uint8_t> e = ProjectBytes(h);
    mrd::StabCacheView v;
    CHECK(Open(e, &v) == mrd::StabCacheStatus::Empty && e.size() == 64);
    CHECK(h.bad_handle_ops == 0);
    (void)fx;
}

void TestStatusNoAnalysis(const Footage& fx) {
    std::printf("status line without an analysis\n");
    auto h = NewHost(fx);
    CHECK(Status(*h, 3) == "No analysis (Live)");
    CHECK(h->ParamUiFlags(kParam_AnalysisStatus) & PF_PUI_DISABLED);
    SetParam(*h, kParam_MotionSource, 2);
    CHECK(Status(*h, 3) == "No analysis: using Live");
    // A refusal of PF_UpdateParamUI is cosmetic: never an error to the host.
    h->fail_param_ui = true;
    CHECK(h->UpdateParamsUi(3).err == PF_Err_NONE);
    h->fail_param_ui = false;
    CHECK(h->bad_handle_ops == 0);
}

// UPDATE_PARAMS_UI without an arbitrary handle in params[] (not promised by the SDK): the status is read by a checkout and
// still tells the truth, with the committed value (not the checkout of a pending edit) behind it.
void TestStatusWithoutHandle(const Footage& fx) {
    std::printf("status line when the host passes no arbitrary handle in UPDATE_PARAMS_UI\n");
    auto h = NewHost(fx);
    CHECK(Analyze(*h).err == PF_Err_NONE);
    CHECK(Status(*h, 3) == "Analyzed: 24 frames");
    h->update_ui_null_arb = true;
    CHECK(Status(*h, 3) == "Analyzed: 24 frames");
    SetParam(*h, kParam_MotionSource, 1);
    CHECK(Status(*h, 3) == "Analysis ready: 24 frames");
    CHECK(h->PressButton(kParam_ResetAnalysis, 3).err == PF_Err_NONE);
    CHECK(Status(*h, 3) == "No analysis (Live)");
    h->update_ui_null_arb = false;
    CHECK(h->bad_handle_ops == 0);
}

void TestAnalyze(const Footage& fx) {
    std::printf("Analyze: the value, the checkouts, the status, undo model, determinism\n");
    auto h = NewHost(fx);
    const int handles0 = h->HandlesOutstanding();
    int last_total = -1;
    h->on_progress = [&](int done, int total) {
        last_total = total;
        return done > total;
    };
    const UiResult r = Analyze(*h, 3);
    CHECK(r.err == PF_Err_NONE);
    CHECK(!r.message);
    CHECK(r.param_checkouts == N && r.checkouts_open == 0);  // one checkout per frame, all checked in (RAII)
    CHECK(h->progress_calls >= N && last_total == N);
    CHECK(h->bad_handle_ops == 0);
    CHECK(h->resize_calls >= 1);                             // the value grew from 64 bytes: resized, written back
    // Motion Source switched to Analyzed, as part of the same press.
    CHECK(Popup(*h, kParam_MotionSource) == 2);
    // The stored value (the PROJECT's, what a render reads): the bytes of an analysis of exactly this footage.
    const std::vector<uint8_t> bytes = ProjectBytes(*h);
    mrd::StabCacheView v;
    CHECK(Open(bytes, &v) == mrd::StabCacheStatus::Ok);
    CHECK(bytes.size() == mrd::StabCacheBytes(N) && bytes.size() == 64u + 24u * N);
    CHECK(v.count == N && v.first_frame == 0 && v.motion == 1);
    CHECK(v.time_step == 100 && v.time_scale == 2400 && v.layer_w == W && v.layer_h == H);
    CHECK(v.key == ExpectedKey());
    const double err = PoseError(v, fx.shakes);
    std::printf("  poses: worst error %.4f px over %d frames, weak %u, %zu bytes\n", err, N, v.weak, bytes.size());
    CHECK(err < 0.05);
    CHECK(v.weak == 0);
    // Signatures stored are those of the frames.
    for (int f = 0; f < N; f += 5) {
        mrd::StabCacheFrame sf;
        CHECK(v.Get(f, &sf));
        uint8_t sig[8];
        std::vector<mrd::PxF> px((size_t)W * H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float* q = fx.full[(size_t)f].at(x, y);
                px[(size_t)y * W + x] = mrd::PxF{q[3], q[0], q[1], q[2]};  // PxF is {alpha, red, green, blue}
            }
        mrd::StabSigCompute(mrd::ConstView<mrd::PxF>{px.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, W, H, 0, 0, sig);
        CHECK(mrd::StabSigMatch(sig, sf.sig));
    }
    // The status line (also right after the press: the effect refreshed it).
    CHECK(h->ParamName(kParam_AnalysisStatus) == "Analyzed: 24 frames");
    CHECK(Status(*h, 3) == "Analyzed: 24 frames");
    CHECK(Status(*h, 0) == "Analyzed: 24 frames");   // the layer's own ends are not interior: every frame is served
    CHECK(Status(*h, N - 1) == "Analyzed: 24 frames");
    SetParam(*h, kParam_MotionSource, 1);
    CHECK(Status(*h, 3) == "Analysis ready: 24 frames");
    SetParam(*h, kParam_MotionSource, 2);
    // Handles: the project's value is the only one more than before (the default PF_ADD_PARAM was given stays with the host).
    CHECK(h->HandlesOutstanding() == handles0 + 1);
    // A second press of the same footage gives the same bytes: the analysis is deterministic (thread schedule included).
    const UiResult r2 = Analyze(*h, 7);
    CHECK(r2.err == PF_Err_NONE && !r2.message);
    CHECK(ProjectBytes(*h) == bytes);
    CHECK(h->bad_handle_ops == 0);
    CHECK(h->HandlesOutstanding() == handles0 + 1);  // the old value was disposed through the effect, not leaked
    // Without PF_ChangeFlag_CHANGED_VALUE the project would have kept the old value: prove the model has teeth by pressing
    // a button the effect does not own (Reset's neighbour, the status line): nothing changes.
    const UiResult r3 = h->PressButton(kParam_AnalysisStatus, 3);
    CHECK(r3.err == PF_Err_NONE && ProjectBytes(*h) == bytes);
}

void TestResetAndCancel(const Footage& fx) {
    std::printf("Reset Analysis, cancel, host failure, memory failure, refusals\n");
    auto h = NewHost(fx);
    CHECK(Analyze(*h).err == PF_Err_NONE);
    const std::vector<uint8_t> bytes = ProjectBytes(*h);
    CHECK(bytes.size() == 64u + 24u * N);
    // Cancel from the progress bar: nothing stored, nothing switched, no message, nothing left checked out.
    SetParam(*h, kParam_MotionSource, 1);
    h->on_progress = [](int done, int) { return done >= 5; };
    UiResult c = Analyze(*h);
    CHECK(c.err == PF_Err_NONE && !c.message && c.checkouts_open == 0);
    CHECK(ProjectBytes(*h) == bytes && Popup(*h, kParam_MotionSource) == 1);
    h->on_progress = nullptr;
    // A failing checkout part-way: a message, nothing stored, everything checked in.
    h->fail_checkout_at = 10;
    UiResult f = Analyze(*h);
    CHECK(f.err == PF_Err_NONE && f.message && Has(f.msg, "MRD Stabilize") && Has(f.msg, "frame 10") && f.checkouts_open == 0);
    CHECK(ProjectBytes(*h) == bytes && Popup(*h, kParam_MotionSource) == 1);
    h->fail_checkout_at = -1;
    // Out of memory when keeping the result: the old value is intact and valid, a message says so.
    h->alloc_limit = 200;
    UiResult m = Analyze(*h);
    CHECK(m.err == PF_Err_NONE && m.message && Has(m.msg, "could not keep"));
    CHECK(ProjectBytes(*h) == bytes && Popup(*h, kParam_MotionSource) == 1);
    h->alloc_limit = 0;
    // A composition below Full resolution: refused before a single frame is checked out.
    UiResult half = Analyze(*h, 3, 2);
    CHECK(half.err == PF_Err_NONE && half.message && Has(half.msg, "Full resolution") && half.param_checkouts == 0);
    CHECK(ProjectBytes(*h) == bytes);
    // Reset: the empty analysis (64 bytes), the status says so, Motion Source is left alone.
    UiResult rs = h->PressButton(kParam_ResetAnalysis, 3);
    CHECK(rs.err == PF_Err_NONE && !rs.message);
    const std::vector<uint8_t> e = ProjectBytes(*h);
    CHECK(e.size() == 64 && Open(e) == mrd::StabCacheStatus::Empty);
    CHECK(Popup(*h, kParam_MotionSource) == 1);
    CHECK(Status(*h, 3) == "No analysis (Live)");
    SetParam(*h, kParam_MotionSource, 2);
    CHECK(Status(*h, 3) == "No analysis: using Live");
    // Reset twice: still fine.
    CHECK(h->PressButton(kParam_ResetAnalysis, 3).err == PF_Err_NONE && ProjectBytes(*h) == e);
    CHECK(h->bad_handle_ops == 0);
}

// An analysis whose frame 10 is deliberately off by (bx, by): its path at frame 10 moves by a known amount, so a render
// that reads the value shows it and one that does not cannot.
std::vector<uint8_t> BiasedAnalysis(MockHost& h, int frame, float bx, float by) {
    mrd::StabCache c;
    const std::vector<uint8_t> cur = ProjectBytes(h);
    CHECK(mrd::StabCacheParse(cur.data(), cur.size(), &c) == mrd::StabCacheStatus::Ok);
    if ((size_t)frame >= c.frames.size()) return cur;  // nothing was analyzed (a failure reported above)
    c.frames[(size_t)frame].ex += bx;
    c.frames[(size_t)frame].ey += by;
    std::vector<uint8_t> out;
    mrd::StabCacheSerialize(c, &out);
    return out;
}

// What the effect must render for `frame` from an analysis (Position, defaults): the core's own functions.
Image Reference(const Image& cur_img, const std::vector<uint8_t>& blob, int frame, int total, int smoothing = 4) {
    mrd::StabCacheView v;
    CHECK(Open(blob, &v) == mrd::StabCacheStatus::Ok);
    mrd::StabArgs a;
    a.lw = W;
    a.lh = H;
    a.r = 16;
    a.cur_w = 1.f;
    a.amount = 1.f;
    a.max_corr = 50.f;
    a.zoom = 1.f;
    a.edge = 1;
    int off[16], n = 0;
    for (int k = -smoothing; k <= smoothing; ++k)
        if (k != 0) off[n++] = k;
    a.n = n;
    for (int k = 0; k < n; ++k) a.w[k] = (float)(smoothing + 1 - std::abs(off[k])) / (float)(smoothing + 1);
    mrd::StabPathQuery q;
    q.frame = frame;
    q.off = off;
    q.ds = 1.f;
    q.total_frames = total;
    float mx = 0, my = 0, A = 0, B = 0;
    uint8_t sig[8];
    CHECK(mrd::StabAnalyzedPath(v, q, a, &mx, &my, &A, &B, sig));
    std::vector<mrd::PxF> src((size_t)W * H), dst((size_t)W * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float* p = cur_img.at(x, y);
            src[(size_t)y * W + x] = mrd::PxF{p[3], p[0], p[1], p[2]};  // PxF is {alpha, red, green, blue}
        }
    mrd::StabApply(mrd::ConstView<mrd::PxF>{src.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
                   mrd::View<mrd::PxF>{dst.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, a, mx, my, A, B);
    Image out(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const mrd::PxF& p = dst[(size_t)y * W + x];
            float* q2 = out.at(x, y);
            q2[0] = p.red;
            q2[1] = p.green;
            q2[2] = p.blue;
            q2[3] = p.alpha;
        }
    return out;
}

void TestRender(const Footage& fx) {
    std::printf("render: the project's value reaches the pixels; Analyzed vs Live; cache key\n");
    auto h = NewHost(fx);
    CHECK(Analyze(*h).err == PF_Err_NONE);
    const std::vector<uint8_t> blob = ProjectBytes(*h);
    const int f = 10;
    // Live (Motion Source: Live) and Analyzed renders of the same frame: on clean footage they agree to a hair, and both moved the picture.
    SetParam(*h, kParam_MotionSource, 1);
    const RenderResult live = RenderFrame(*h, fx.full, f);
    SetParam(*h, kParam_MotionSource, 2);
    const RenderResult an = RenderFrame(*h, fx.full, f);
    CHECK(live.err == PF_Err_NONE && an.err == PF_Err_NONE);
    const Diff dl = Compare(an.img, live.img);
    const Diff din = Compare(live.img, fx.full[(size_t)f]);
    std::printf("  analyzed vs live on clean footage: max |diff| %.4f; live moved the picture by up to %.3f\n", dl.max, din.max);
    CHECK(dl.max < 0.02 && din.max > 0.05);
    CHECK(an.frame_checkouts == 8 && live.frame_checkouts == 8);  // the neighbours stay checked out (the signature fallback needs them)
    // The cache key: Live mixes a constant, Analyzed mixes the frame time and which analysis; two frames differ, a re-render agrees.
    CHECK(live.guid.size() == 20 && an.guid.size() == 20);
    CHECK(std::all_of(live.guid.begin(), live.guid.end(), [](uint8_t b) { return b == 0; }));
    CHECK(an.guid != live.guid);
    const RenderResult an2 = RenderFrame(*h, fx.full, f + 1);
    CHECK(an2.guid != an.guid);
    CHECK(RenderFrame(*h, fx.full, f).guid == an.guid);
    // A different analysis of the same frame: a different digest.
    const std::vector<uint8_t> biased = BiasedAnalysis(*h, f, 3.f, -2.f);
    SetProjectBytes(*h, biased);
    const RenderResult bi = RenderFrame(*h, fx.full, f);
    CHECK(bi.guid != an.guid);
    // The render reads exactly the stored value: with frame 10 off by (3, -2) the picture is the core's resample on that path.
    const Image ref = Reference(fx.full[(size_t)f], biased, f, N);
    const Diff db = Compare(bi.img, ref);
    const Image ref_un = Reference(fx.full[(size_t)f], blob, f, N);
    const Diff dun = Compare(an.img, ref_un);
    std::printf("  render vs the core's resample on the stored path: max |diff| %.2g (biased) %.2g (as analyzed)\n", db.max, dun.max);
    CHECK(db.max < 1e-5 && dun.max < 1e-5);
    CHECK(Compare(bi.img, an.img).max > 0.05);  // and the bias is visible: the value is what renders
    // Frames of the analysis' first and last frame render on it too (no interior end).
    SetProjectBytes(*h, blob);
    for (int fr : {0, N - 1}) {
        const RenderResult r = RenderFrame(*h, fx.full, fr);
        const Image rf = Reference(fx.full[(size_t)fr], blob, fr, N);
        std::printf("  frame %d: render vs reference max %.3g\n", fr, Compare(r.img, rf).max);
        CHECK(r.err == PF_Err_NONE && Compare(r.img, rf).max < 1e-5);
    }
    // Smoothing / Correction / Zoom / Edges are live parameters: no re-analysis, the status stays "Analyzed".
    SetParam(*h, kParam_Smoothing, 2);
    SetParam(*h, kParam_Correction, 60);
    SetParam(*h, kParam_Zoom, 110);
    CHECK(Status(*h, f) == "Analyzed: 24 frames");
    const RenderResult s2 = RenderFrame(*h, fx.full, f);
    CHECK(s2.err == PF_Err_NONE && Compare(s2.img, an.img).max > 0.02);
    SetParam(*h, kParam_Smoothing, 4);
    SetParam(*h, kParam_Correction, 100);
    SetParam(*h, kParam_Zoom, 100);
    // Depths: the same value renders in 8 and 16 bpc.
    for (Depth d : {Depth::k8, Depth::k16}) {
        const RenderResult rd = RenderFrame(*h, fx.full, f, d);
        CHECK(rd.err == PF_Err_NONE && Compare(rd.img, an.img).max < (d == Depth::k8 ? 0.02 : 0.003));
    }
    CHECK(h->bad_handle_ops == 0 && h->suites_outstanding == 0);
}

void TestStale(const Footage& fx) {
    std::printf("an analysis that is out of date renders Live\n");
    auto h = NewHost(fx);
    CHECK(Analyze(*h).err == PF_Err_NONE);
    const int f = 10;
    SetParam(*h, kParam_MotionSource, 1);
    const RenderResult live = RenderFrame(*h, fx.full, f);
    SetParam(*h, kParam_MotionSource, 2);
    const RenderResult an = RenderFrame(*h, fx.full, f);
    CHECK(Compare(an.img, live.img).max > 0.0);  // not bit-identical: the analysis is in use
    // Each measurement setting invalidates; the render is then bit-identical to Live (and says so in the status).
    struct Case {
        int idx;
        double value;
        const char* name;
    };
    const Case cases[] = {{kParam_SearchRange, 20, "Search Range"}, {kParam_Accuracy, 1, "Accuracy"},
                          {kParam_Subpixel, 0, "Subpixel"}, {kParam_Motion, 2, "Motion (Position -> Rotation & Scale)"}};
    for (const Case& c : cases) {
        const PF_ParamDef keep = h->Param(c.idx);
        SetParam(*h, c.idx, c.value);
        CHECK(Status(*h, f) == "Out of date: using Live");
        SetParam(*h, kParam_MotionSource, 1);
        const RenderResult lv = RenderFrame(*h, fx.full, f);
        SetParam(*h, kParam_MotionSource, 2);
        const RenderResult st = RenderFrame(*h, fx.full, f);
        std::printf("  %-40s status: out of date; render == Live: %s\n", c.name, Compare(st.img, lv.img).same ? "bit-identical" : "DIFFERENT");
        CHECK(st.err == PF_Err_NONE && Compare(st.img, lv.img).same);
        CHECK(st.guid.size() == 20 && std::all_of(st.guid.begin(), st.guid.end(), [](uint8_t b) { return b == 0; }));  // keyed like Live
        h->MutableParam(c.idx) = keep;
        CHECK(Status(*h, f) == "Analyzed: 24 frames");
    }
    // The layer's size / the frame rate are part of the key too.
    h->SetLayerSize(W + 2, H);
    CHECK(Status(*h, f) == "Out of date: using Live");
    h->SetLayerSize(W, H);
    CHECK(Status(*h, f) == "Analyzed: 24 frames");
    // A Position, Rotation & Scale analysis also serves Position (the whole-grid match is identical); the reverse is stale.
    {
        auto h2 = NewHost(fx);
        SetParam(*h2, kParam_Motion, 2);
        CHECK(Analyze(*h2).err == PF_Err_NONE);
        mrd::StabCacheView v;
        const std::vector<uint8_t> b2 = ProjectBytes(*h2);
        CHECK(Open(b2, &v) == mrd::StabCacheStatus::Ok && v.motion == 2);
        CHECK(Status(*h2, f) == "Analyzed: 24 frames");
        SetParam(*h2, kParam_Motion, 1);
        CHECK(Status(*h2, f) == "Analyzed: 24 frames");
    }
    CHECK(h->bad_handle_ops == 0);
}

void TestRanges(const Footage& fx) {
    std::printf("ranges: a partial analysis, interior ends, frames not analyzed\n");
    auto h = NewHost(fx);
    // An analysis of frames 6..17 only (made with the core's own analyzer), as the project value.
    mrd::StabAnalyzerConfig cfg;
    cfg.lw = W;
    cfg.lh = H;
    cfg.search_range = 16;
    cfg.gx = 24;
    cfg.gy = 16;
    mrd::StabAnalyzer an(cfg);
    for (int i = 6; i <= 17; ++i) {
        std::vector<uint8_t> plane((size_t)W * H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float* q = fx.full[(size_t)i].at(x, y);
                plane[(size_t)y * W + x] = (uint8_t)mrd::StabQ(mrd::F4{q[0], q[1], q[2], q[3]});
            }
        uint8_t sig[8];
        const mrd::ConstView<mrd::PxQ> pv{reinterpret_cast<const mrd::PxQ*>(plane.data()), W, H, W};
        mrd::StabSigCompute(pv, W, H, 0, 0, sig);
        an.Add(plane.data(), W, sig);
    }
    mrd::StabCache c;
    an.Finish(&c, nullptr);
    c.key = ExpectedKey();
    c.first_frame = 6;
    c.time_step = 100;
    c.time_scale = 2400;
    c.layer_w = W;
    c.layer_h = H;
    std::vector<uint8_t> bytes;
    mrd::StabCacheSerialize(c, &bytes);
    SetProjectBytes(*h, bytes);
    SetParam(*h, kParam_MotionSource, 2);
    // Smoothing 4 centered: a frame within 4 of an interior end (6 or 17, the layer being 24 frames long) would see a shorter
    // window than Live's: those render Live; frames 10 .. 13 render on the analysis.
    const char* kLive = "Frame not analyzed: Live";
    for (int f : {0, 5, 6, 9, 14, 17, 18, 23}) CHECK(Status(*h, f) == kLive);
    for (int f : {10, 11, 12, 13}) CHECK(Status(*h, f) == "Analyzed: 12 frames");
    SetParam(*h, kParam_MotionSource, 1);
    for (int f : {3, 7, 12, 16, 20}) {
        SetParam(*h, kParam_MotionSource, 1);
        const RenderResult lv = RenderFrame(*h, fx.full, f);
        SetParam(*h, kParam_MotionSource, 2);
        const RenderResult r = RenderFrame(*h, fx.full, f);
        const bool in = f >= 10 && f <= 13;
        CHECK(r.err == PF_Err_NONE);
        CHECK(Compare(r.img, lv.img).same == !in);  // served frames use the analysis, the others are Live bit for bit
    }
    CHECK(h->bad_handle_ops == 0);
}

void TestSignatureGate(const Footage& fx, bool with_gpu) {
    std::printf("the signature gate: the analysis is not given to other footage (CPU%s)\n", with_gpu ? " and Metal" : "");
    const Footage other(N, 1);  // another scene, same size and frame rate
    auto h = NewHost(fx);
    std::string why;
    const bool gpu = with_gpu && h->GpuSetup(&why);
    if (with_gpu) CHECK(gpu);
    CHECK(Analyze(*h).err == PF_Err_NONE);
    const int f = 10;
    // The analysis with frame 10 deliberately off, so that "the analysis was used" shows.
    SetProjectBytes(*h, BiasedAnalysis(*h, f, 3.f, -2.f));
    for (int g = 0; g <= (gpu ? 1 : 0); ++g) {
        const bool on_gpu = g == 1;
        const char* dev = on_gpu ? "Metal" : "CPU";
        SetParam(*h, kParam_MotionSource, 2);
        h->SetClip(fx.ClipAt());
        const RenderResult mine = RenderFrame(*h, fx.full, f, Depth::k32, on_gpu);   // the footage it was made from
        h->SetClip(other.ClipAt());
        const RenderResult foreign = RenderFrame(*h, other.full, f, Depth::k32, on_gpu);  // other footage under the same effect
        SetParam(*h, kParam_MotionSource, 1);
        const RenderResult live_foreign = RenderFrame(*h, other.full, f, Depth::k32, on_gpu);
        h->SetClip(fx.ClipAt());
        const RenderResult live_mine = RenderFrame(*h, fx.full, f, Depth::k32, on_gpu);
        CHECK(mine.err == PF_Err_NONE && foreign.err == PF_Err_NONE && live_mine.err == PF_Err_NONE && live_foreign.err == PF_Err_NONE);
        const Diff d_mine = Compare(mine.img, live_mine.img);
        const Diff d_for = Compare(foreign.img, live_foreign.img);
        std::printf("  %-5s same footage vs Live: max |diff| %.3f (the biased path is used); other footage vs Live: %s\n", dev,
                    d_mine.max, d_for.same ? "bit-identical (rejected, matched live)" : "DIFFERENT");
        CHECK(d_mine.max > 0.05);
        CHECK(d_for.same);
    }
    // The CPU result on the same footage is the core's resample of the stored path; the GPU agrees with the CPU.
    if (gpu) {
        SetParam(*h, kParam_MotionSource, 2);
        const RenderResult c = RenderFrame(*h, fx.full, f, Depth::k32, false), m = RenderFrame(*h, fx.full, f, Depth::k32, true);
        CHECK(Compare(c.img, m.img).max < 6.1e-5);
        for (int fr : {0, 4, 12, N - 1}) {
            const RenderResult cc = RenderFrame(*h, fx.full, fr, Depth::k32, false), mm = RenderFrame(*h, fx.full, fr, Depth::k32, true);
            CHECK(cc.err == PF_Err_NONE && mm.err == PF_Err_NONE && Compare(cc.img, mm.img).max < 6.1e-5);
        }
        CHECK(h->gpu_worlds_outstanding == 0);
    }
    CHECK(h->bad_handle_ops == 0);
}

void TestDamagedValues(const Footage& fx) {
    std::printf("damaged, truncated and newer values never fail a render\n");
    auto h = NewHost(fx);
    CHECK(Analyze(*h).err == PF_Err_NONE);
    const std::vector<uint8_t> good = ProjectBytes(*h);
    const int f = 10;
    SetParam(*h, kParam_MotionSource, 1);
    const RenderResult live = RenderFrame(*h, fx.full, f);
    SetParam(*h, kParam_MotionSource, 2);
    // Loaded from a project file as damaged: the value is the empty analysis (UNFLATTEN), render and status say Live.
    for (size_t k = 0; k < 4; ++k) {
        std::vector<uint8_t> bad = good;
        if (k == 0) bad.resize(bad.size() / 2);
        if (k == 1) bad[100] ^= 0x40;       // a record
        if (k == 2) bad[10] ^= 0x01;        // the header
        if (k == 3) std::fill(bad.begin(), bad.end(), 0xAB);
        SetProjectBytes(*h, bad);
        CHECK(Open(ProjectBytes(*h)) == mrd::StabCacheStatus::Empty);
        CHECK(Status(*h, f) == "No analysis: using Live");
        const RenderResult r = RenderFrame(*h, fx.full, f);
        CHECK(r.err == PF_Err_NONE && Compare(r.img, live.img).same);
    }
    // A newer plug-in's analysis is kept untouched (it round-trips through FLATTEN) and rendered Live here.
    {
        std::vector<uint8_t> newer = good;
        newer[4] = 2;  // version 2
        const uint32_t crc = mrd::StabCrc32(newer.data(), 60);
        for (int i = 0; i < 4; ++i) newer[60 + (size_t)i] = (uint8_t)(crc >> (8 * i));
        SetProjectBytes(*h, newer);
        CHECK(ProjectBytes(*h) == newer);
        CHECK(Status(*h, f) == "Newer analysis: redo it");
        CHECK(Compare(RenderFrame(*h, fx.full, f).img, live.img).same);
        // Pressing Analyze replaces it with ours (the user asked).
        CHECK(Analyze(*h).err == PF_Err_NONE);
        CHECK(ProjectBytes(*h) == good);
    }
    // A handle of a size nobody wrote (10 bytes): reads as no analysis, never as a crash.
    {
        PF_Handle odd = h->CbNewHandle(10);
        h->SetArbitrary(kParam_AnalysisData, odd);
        CHECK(Status(*h, f) == "No analysis: using Live");
        CHECK(Compare(RenderFrame(*h, fx.full, f).img, live.img).same);
        CHECK(Open(ProjectBytes(*h)) != mrd::StabCacheStatus::Ok);  // whatever it flattens to, it never reads as an analysis
    }
    CHECK(h->bad_handle_ops == 0);
}

void TestDepthsAndHoles(const Footage& fx) {
    std::printf("project depth 8 / 16 / 32 bpc, frames without pixels\n");
    std::vector<double> errs;
    std::vector<uint8_t> bytes32;
    for (Depth d : {Depth::k32, Depth::k16, Depth::k8}) {
        auto h = NewHost(fx, d);
        CHECK(Analyze(*h).err == PF_Err_NONE);
        mrd::StabCacheView v;
        const std::vector<uint8_t> b = ProjectBytes(*h);
        CHECK(Open(b, &v) == mrd::StabCacheStatus::Ok && v.count == N);
        errs.push_back(PoseError(v, fx.shakes));
        if (d == Depth::k32) bytes32 = b;
        CHECK(h->bad_handle_ops == 0);
    }
    std::printf("  pose error at 32f / 16 / 8 bpc: %.4f / %.4f / %.4f px\n", errs[0], errs[1], errs[2]);
    CHECK(errs[0] < 0.05 && errs[1] < 0.05 && errs[2] < 0.08);
    // Frames the host has no pixels for: carried between the frames that have them, counted weak, the rest accurate.
    {
        auto h = NewHost(fx);
        h->SetClip(fx.ClipAt({8, 9}));
        const UiResult r = Analyze(*h);
        CHECK(r.err == PF_Err_NONE && !r.message);
        mrd::StabCacheView v;
        const std::vector<uint8_t> hb = ProjectBytes(*h);  // the view points into these bytes: keep them alive
        CHECK(Open(hb, &v) == mrd::StabCacheStatus::Ok && v.count == N);
        CHECK(v.weak == 2);
        std::printf("  two frames without pixels: poses of the others: worst error %.4f px, weak %u\n",
                    PoseError(v, fx.shakes, {8, 9}), v.weak);
        CHECK(PoseError(v, fx.shakes, {8, 9}) < 0.05);
        // The two frames themselves lie on the line between their neighbours (their pixels are not there to say more).
        mrd::StabCacheFrame f7, f8, f9, f10;
        CHECK(v.Get(7, &f7) && v.Get(8, &f8) && v.Get(9, &f9) && v.Get(10, &f10));
        CHECK(std::fabs(f8.ex - (f7.ex + (f10.ex - f7.ex) / 3.f)) < 1e-2 && std::fabs(f9.ex - (f7.ex + 2.f * (f10.ex - f7.ex) / 3.f)) < 1e-2);
        CHECK(Status(*h, 3) == "Analyzed: 24 fr, weak 2");
    }
    // A layer with no pixels at all: refused with a message, nothing stored.
    {
        auto h = NewHost(fx);
        std::vector<int> all;
        for (int i = 0; i < N; ++i) all.push_back(i);
        h->SetClip(fx.ClipAt(all));
        const UiResult r = Analyze(*h);
        CHECK(r.err == PF_Err_NONE && r.message && Has(r.msg, "no pixels"));
        CHECK(ProjectBytes(*h).size() == 64);
    }
}

// The signature gate must not reject the footage it was made from when the project's depth or the preview resolution
// differ from the ones the analysis was made at (8 bpc analysis, 32 bpc / 16 bpc / half-resolution renders).
void TestGateRobustness(const Footage& fx) {
    std::printf("the gate accepts the same footage at another depth and resolution\n");
    std::vector<Image> half;
    for (int t = 0; t < N; ++t) half.push_back(MakeImage(W / 2, H / 2, 2, fx.shakes[(size_t)t], 0));
    Clip half_clip;
    half_clip.frames = N;
    half_clip.frame = [&half](int f) -> const Image* { return f >= 0 && f < N ? &half[(size_t)f] : nullptr; };
    auto h = NewHost(fx, Depth::k8);  // analyzed in an 8 bpc project
    CHECK(Analyze(*h).err == PF_Err_NONE);
    const int f = 10;
    // The analysis with frame 10 off by (3, -2): "accepted" = the render shows it, "rejected" = it is Live.
    SetProjectBytes(*h, BiasedAnalysis(*h, f, 3.f, -2.f));
    struct Case {
        const char* name;
        Depth depth;
        int den;
    };
    const Case cases[] = {{"8 bpc, full", Depth::k8, 1}, {"16 bpc, full", Depth::k16, 1}, {"32 bpc, full", Depth::k32, 1},
                          {"32 bpc, half resolution", Depth::k32, 2}, {"8 bpc, half resolution", Depth::k8, 2}};
    for (const Case& c : cases) {
        h->SetClip(c.den == 2 ? half_clip : fx.ClipAt());
        const std::vector<Image>& src = c.den == 2 ? half : fx.full;
        SetParam(*h, kParam_MotionSource, 1);
        const RenderResult lv = RenderFrame(*h, src, f, c.depth, false, c.den);
        SetParam(*h, kParam_MotionSource, 2);
        const RenderResult an = RenderFrame(*h, src, f, c.depth, false, c.den);
        CHECK(lv.err == PF_Err_NONE && an.err == PF_Err_NONE);
        const Diff d = Compare(an.img, lv.img);
        std::printf("  %-26s analysis vs Live: max |diff| %.3f (%s)\n", c.name, d.max, d.max > 0.03 ? "accepted" : "REJECTED");
        CHECK(d.max > 0.03);  // the biased path shows: the signature of the 8 bpc analysis matched this render
    }
    h->SetClip(fx.ClipAt());
    // The path scales with the preview resolution: an unbiased analysis at half resolution agrees with Live there.
    CHECK(Analyze(*h).err == PF_Err_NONE);
    h->SetClip(half_clip);
    SetParam(*h, kParam_MotionSource, 1);
    const RenderResult lvh = RenderFrame(*h, half, f, Depth::k32, false, 2);
    SetParam(*h, kParam_MotionSource, 2);
    const RenderResult anh = RenderFrame(*h, half, f, Depth::k32, false, 2);
    // The analysis is stored in full-resolution px and a half-resolution render scales it by 1/2: it must land where the
    // full-resolution render put the picture (here the full-resolution Live render, 2 x 2 box-filtered to half size).
    // Live at half resolution is NOT the reference: it measures on a quarter of the pixels and is the coarser of the two
    // (it differs from the reference by far more than the analysis does). The picture's own border is left out: where
    // the edge falls is a hard step (Edges: Transparent).
    h->SetClip(fx.ClipAt());
    SetParam(*h, kParam_MotionSource, 1);
    const RenderResult lvf = RenderFrame(*h, fx.full, f, Depth::k32, false, 1);
    h->SetClip(half_clip);
    Image box(W / 2, H / 2);
    for (int y = 0; y < H / 2; ++y)
        for (int x = 0; x < W / 2; ++x)
            for (int c = 0; c < 4; ++c)
                box.at(x, y)[c] = 0.25f * (lvf.img.at(2 * x, 2 * y)[c] + lvf.img.at(2 * x + 1, 2 * y)[c] +
                                           lvf.img.at(2 * x, 2 * y + 1)[c] + lvf.img.at(2 * x + 1, 2 * y + 1)[c]);
    const double an_err = Compare(anh.img, box, 4).max, live_err = Compare(lvh.img, box, 4).max;
    std::printf("  half resolution, unbiased analysis: max |diff| %.4f from the full-resolution result (Live at half resolution: %.4f)\n",
                an_err, live_err);
    CHECK(lvf.err == PF_Err_NONE && lvh.err == PF_Err_NONE && anh.err == PF_Err_NONE && an_err < 0.03 && an_err < live_err &&
          Compare(lvh.img, half[f], 4).max > 0.03);
    CHECK(h->bad_handle_ops == 0);
}

// Footage that cannot be measured: the analysis says so (weak) and tells the user.
void TestHonestQuality() {
    std::printf("honest quality: footage with nothing to measure\n");
    std::mt19937 rng(5);
    std::vector<Image> noise;
    for (int t = 0; t < N; ++t) {
        Image img(W, H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float v = 0.5f + 0.04f * ((float)(rng() & 0xFFFF) / 65535.f - 0.5f);
                float* q = img.at(x, y);
                q[0] = q[1] = q[2] = v;
                q[3] = 1.f;
            }
        noise.push_back(img);
    }
    Footage fx(N);
    fx.full = noise;
    auto h = NewHost(fx);
    const UiResult r = Analyze(*h);
    CHECK(r.err == PF_Err_NONE && r.message && Has(r.msg, "too little texture"));
    mrd::StabCacheView v;
    const std::vector<uint8_t> nb = ProjectBytes(*h);
    CHECK(Open(nb, &v) == mrd::StabCacheStatus::Ok && v.weak == (uint32_t)N);
    CHECK(Status(*h, 3) == "Analyzed: 24 fr, weak 24");
    // ... and it does no harm: the render is the picture itself (nothing to follow), where Live would chase noise.
    const RenderResult an = RenderFrame(*h, fx.full, 10);
    CHECK(an.err == PF_Err_NONE && Compare(an.img, fx.full[10]).max < 1e-5);
}

// A layer longer than the analysis' cap: the window of 16384 frames around the current one.
void TestCap() {
    std::printf("a layer longer than 16384 frames (a tiny layer: the cap, not the pixels, is the point)\n");
    constexpr int LW = 24, LH = 24, COUNT = 16384, TOTAL = COUNT + 5000;
    // One picture for every frame (the host serves the same image: nothing moves, only the range matters).
    // Value noise with a 3 px cell: random (no repeat to confuse the match), correlated over a few pixels (a peak with a
    // flank), sharp enough to find in 24 px. (A smooth sum of sines has too little to match on this size, and white noise
    // is, rightly, not trusted: its perfect match is indistinguishable from a chance one.)
    auto hash = [](int x, int y) {
        uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return (float)(h & 0xFFFFFF) / 16777215.f;
    };
    Image still(LW, LH);
    for (int y = 0; y < LH; ++y)
        for (int x = 0; x < LW; ++x) {
            const float gx = ((float)x + 0.5f) / 3.f, gy = ((float)y + 0.5f) / 3.f;
            const int ix = (int)std::floor(gx), iy = (int)std::floor(gy);
            float u = gx - (float)ix, v = gy - (float)iy;
            u = u * u * (3.f - 2.f * u);
            v = v * v * (3.f - 2.f * v);
            const float a = hash(ix, iy), b = hash(ix + 1, iy), c2 = hash(ix, iy + 1), d = hash(ix + 1, iy + 1);
            const float val = (a + (b - a) * u) * (1.f - v) + (c2 + (d - c2) * u) * v;
            float* q = still.at(x, y);
            q[0] = q[1] = q[2] = val;
            q[3] = 1.f;
        }
    std::unique_ptr<MockHost> h(new MockHost(EffectMain));
    CHECK(h->GlobalSetup() == PF_Err_NONE && h->ParamsSetup() == PF_Err_NONE);
    h->SetLayerSize(LW, LH);
    Clip c;
    c.frames = TOTAL;
    c.frame = [&](int f) -> const Image* { return f >= 0 && f < TOTAL ? &still : nullptr; };
    h->SetClip(c);
    SetParam(*h, kParam_Accuracy, 1);  // Low: the cost of 16384 frames on a 24 x 24 layer stays small
    const UiResult r = h->PressButton(kParam_Analyze, 12000);
    CHECK(r.err == PF_Err_NONE);
    mrd::StabCacheView v;
    const std::vector<uint8_t> cb = ProjectBytes(*h);
    CHECK(Open(cb, &v) == mrd::StabCacheStatus::Ok);
    CHECK(v.count == (uint32_t)COUNT && v.first_frame == 12000 - COUNT / 2);  // the window around the current frame
    CHECK(cb.size() == 64u + 24u * (size_t)COUNT);
    CHECK(r.param_checkouts == COUNT && r.checkouts_open == 0);
    std::printf("  frames %d .. %d analyzed, weak %u, message: %s\n", v.first_frame, v.first_frame + COUNT - 1, v.weak,
                r.message ? r.msg.c_str() : "(none)");
    // The user is told which frames (unless the more important thing to say is that nothing could be measured).
    CHECK(r.message && (Has(r.msg, "frames 3808 to 20191") || Has(r.msg, "too little texture")));
    // Inside the window the analysis serves, outside (and within the smoothing window of an interior end) it does not.
    char want[40];
    if (v.weak == 0) std::snprintf(want, sizeof want, "Analyzed: %d frames", COUNT);
    else std::snprintf(want, sizeof want, "Analyzed: %d fr, weak %u", COUNT, v.weak);
    CHECK(Status(*h, 12000) == want);
    CHECK(Status(*h, 100) == "Frame not analyzed: Live");
    CHECK(Status(*h, TOTAL - 1) == "Frame not analyzed: Live");
    CHECK(Status(*h, v.first_frame + 2) == "Frame not analyzed: Live");  // inside the window but at its interior start
    // Near the start of the layer the window is clamped to the layer: its start is the layer's own, not interior.
    (void)h->PressButton(kParam_Analyze, 10);
    const std::vector<uint8_t> cb2 = ProjectBytes(*h);
    CHECK(Open(cb2, &v) == mrd::StabCacheStatus::Ok && v.first_frame == 0 && v.count == (uint32_t)COUNT);
    CHECK(Status(*h, 0) == want);
    CHECK(Status(*h, COUNT - 1) == "Frame not analyzed: Live");  // the window's end is interior now (the layer goes on)
    CHECK(h->bad_handle_ops == 0);
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);  // a crash must not eat the last lines
    // --cap: only the 16384-frame test (about half a minute: its own ctest entry); otherwise everything else.
    if (argc > 1 && std::string(argv[1]) == "--cap") {
        TestCap();
        std::printf("%s — %d checks, %d failures\n", g_fail ? "FAILED" : "PASSED", g_checks, g_fail);
        return g_fail ? 1 : 0;
    }
    const Footage fx(N);
    TestSetup(fx);
    TestStatusNoAnalysis(fx);
    TestStatusWithoutHandle(fx);
    TestAnalyze(fx);
    TestResetAndCancel(fx);
    TestRender(fx);
    TestStale(fx);
    TestRanges(fx);
    TestSignatureGate(fx, true);
    TestDamagedValues(fx);
    TestDepthsAndHoles(fx);
    TestGateRobustness(fx);
    TestHonestQuality();
    std::printf("%s — %d checks, %d failures\n", g_fail ? "FAILED" : "PASSED", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
