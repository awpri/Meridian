// smoke_stabilize: compiles Stabilize's exact embedded kernel source on the local Metal device, creates a
// compute pipeline state for EVERY kernel (MrdStabSig / Sad / Pick / Fit / Apply) and runs the effect's real GPU
// dispatch code (aegl::RunStabGpu from aegl/stab_effect.h; the three GPU backend entry points it needs are supplied
// below on raw Metal buffers) against mrd::StabRender:
//   - Live: neighbor frames matched on the GPU (SAD tables, pick, path fit, resample), translation and rotation &
//     scale, Subpixel, both edge modes, Zoom, Correction, Max Correction;
//   - Analyzed (StabArgs::preset): the path computed on the host, written by MrdStabFit and resampled; with the
//     signature check (sig_check) the frame is verified ON THE DEVICE against the signature the analysis stored: a
//     matching frame skips the search, a frame of another clip is matched live, exactly as the CPU does;
//   - the device's signature codes (MrdStabSig) against mrd::StabSigCompute.
// Without After Effects: no host, no PF suites; the GPU worlds are MTLBuffers behind fake PF_EffectWorlds.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "aegl/stab_effect.h"
#include "kernels_metal.h"  // build-generated for stabilize: kMrdMetalSource
#include "mrd/stabilize.h"

namespace {

id<MTLDevice> g_dev = nil;
id<MTLCommandQueue> g_queue = nil;
std::map<std::string, id<MTLComputePipelineState>> g_pso;
int g_dispatches = 0;

constexpr int kBpp = 16;  // GPU_BGRA128

PF_EffectWorld* NewGpuWorld(int w, int h, const float* bgra) {
    PF_EffectWorld* world = new PF_EffectWorld;
    std::memset(world, 0, sizeof(*world));
    world->width = w;
    world->height = h;
    world->rowbytes = w * kBpp;
    world->pix_aspect_ratio = PF_RationalScale{1, 1};
    const NSUInteger bytes = (NSUInteger)w * (NSUInteger)h * kBpp;
    id<MTLBuffer> b = bgra ? [g_dev newBufferWithBytes:bgra length:bytes options:MTLResourceStorageModeShared]
                           : [g_dev newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    if (!bgra) {  // AE hands out uninitialized scratch: poison it, a kernel must never read what it did not write
        float* f = (float*)[b contents];
        for (NSUInteger i = 0; i < bytes / 4; ++i) f[i] = std::nanf("");
    }
    world->data = (PF_PixelPtr)b;  // the +1 retain from new... is released in DisposeWorld
    return world;
}

id<MTLBuffer> BufferOf(const PF_EffectWorld* w) { return (id<MTLBuffer>)w->data; }

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

}  // namespace

// The GPU backend entry points aegl/stab_effect.h calls (aegl/src/gpu_metal.mm in the plug-in).
namespace aegl {

PF_Err GpuCreateWorld(const GpuCtx&, int w, int h, PF_EffectWorld** out) {
    *out = NewGpuWorld(w, h, nullptr);
    return PF_Err_NONE;
}

PF_Err GpuDisposeWorld(const GpuCtx&, PF_EffectWorld* world) {
    [BufferOf(world) release];
    delete world;
    return PF_Err_NONE;
}

PF_Err GpuRun(const GpuCtx&, const GpuDispatch* dispatches, int count) {
    id<MTLCommandBuffer> cmd = [g_queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    for (int i = 0; i < count; ++i) {
        const GpuDispatch& d = dispatches[i];
        auto it = g_pso.find(d.kernel);
        if (it == g_pso.end()) return PF_Err_INTERNAL_STRUCT_DAMAGED;
        id<MTLComputePipelineState> pso = it->second;
        [enc setComputePipelineState:pso];
        for (int w = 0; w < d.n_worlds; ++w) [enc setBuffer:BufferOf(d.worlds[w]) offset:0 atIndex:(NSUInteger)w];
        [enc setBytes:d.values length:d.values_size atIndex:(NSUInteger)d.n_worlds];
        MTLSize tpg = MTLSizeMake([pso threadExecutionWidth], 16, 1);
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(d.grid_w, tpg.width), DivUp(d.grid_h, tpg.height), 1)
            threadsPerThreadgroup:tpg];
        ++g_dispatches;
    }
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    return [cmd error] ? PF_Err_INTERNAL_STRUCT_DAMAGED : PF_Err_NONE;
}

}  // namespace aegl

namespace {

constexpr int W = 96, H = 72;

// A smooth, distinct, non-repeating texture, sampled at exact (sub-pixel) positions: any shift or turn is exact.
float Tex(float x, float y, int c) {
    const float p = 1.7f * (float)c;
    return 0.5f + 0.22f * std::sin(0.31f * x + 0.17f * y + p) + 0.18f * std::sin(0.13f * x - 0.29f * y + 1.f + p) +
           0.07f * std::sin(0.71f * x + 0.11f * y + 2.f * p) + 0.05f * std::sin(0.43f * x - 0.57f * y + 0.5f * p);
}

// The content of the frame shifted by (tx, ty), turned by th and scaled by s about the layer center. `clip` picks the
// texture (another clip has a different picture).
void MakeFrame(float tx, float ty, float th, float s, std::vector<float>* bgra, std::vector<mrd::PxF>* px, int clip = 0) {
    bgra->assign((size_t)W * H * 4, 0.f);
    px->assign((size_t)W * H, mrd::PxF{});
    const float cx = 0.5f * W, cy = 0.5f * H, c = std::cos(th), sn = std::sin(th);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float dx = (float)x + 0.5f - cx - tx, dy = (float)y + 0.5f - cy - ty;
            const float u = cx + (dx * c + dy * sn) / s, v = cy + (-dx * sn + dy * c) / s;
            // Another clip is another scene: its own texture AND its own coarse layout of light and dark (the signature is a
            // 4 x 4 luma thumbnail: statistically alike textures of the same exposure are, by design, not told apart).
            const float ramp = clip == 0 ? 0.f : 0.7f * (((float)x + 0.5f) / (float)W - 0.5f) + 0.5f * (((float)y + 0.5f) / (float)H - 0.5f);
            auto lim = [](float t) { return t < 0.f ? 0.f : (t > 1.f ? 1.f : t); };
            const float b = lim(Tex(u, v, 3 * clip + 0) + ramp), g = lim(Tex(u, v, 3 * clip + 1) + ramp),
                        r = lim(Tex(u, v, 3 * clip + 2) + ramp);
            float* q = &(*bgra)[((size_t)y * W + x) * 4];
            q[0] = b;
            q[1] = g;
            q[2] = r;
            q[3] = 1.f;
            mrd::PxF& p = (*px)[(size_t)y * W + x];
            p.blue = b;
            p.green = g;
            p.red = r;
            p.alpha = 1.f;
        }
}

mrd::ConstView<mrd::PxF> View(const std::vector<mrd::PxF>& v) {
    return mrd::ConstView<mrd::PxF>{v.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
}

struct Result {
    double max_err = 0.0;
    double moved = 0.0;  // max |output - the current frame|: the render really moved the picture
    int dispatches = 0;
    bool ok = false;
    std::vector<float> out;  // the GPU's output (BGRA)
};

// What the signature check does, as the CPU saw it.
enum class Gate { None, Match, Other };

// Runs the effect's GPU code and the CPU engine on the same frames and compares every channel. `cur_clip` is the picture
// the current frame shows; with a preset and Gate::Match / Other the signature the analysis "stored" is that of the same /
// another picture. expect: kStabLive / kStabPreset / kStabPresetRejected, as the CPU reports.
Result Compare(const char* name, mrd::StabArgs a, bool turn_frames, double eps, bool must_move = true, Gate gate = Gate::None,
               mrd::StabSource expect = mrd::kStabLive, int n_neighbors = 6) {
    constexpr int K = 3;
    const int offs[2 * K] = {-3, -2, -1, 1, 2, 3};
    std::vector<std::vector<float>> gbgra(2 * K + 1);
    std::vector<std::vector<mrd::PxF>> gpx(2 * K + 1);
    // slot 0 = the current frame; slots 1.. = the neighbors.
    auto shift = [](int o, float* tx, float* ty) {
        *tx = 2.5f * std::sin(0.8f * (float)o + 0.3f) + 0.37f * (float)o;
        *ty = 1.8f * std::cos(0.6f * (float)o) - 0.21f * (float)o;
    };
    {
        float tx, ty;
        shift(0, &tx, &ty);
        MakeFrame(tx, ty, 0.f, 1.f, &gbgra[0], &gpx[0]);
    }
    a.n = n_neighbors;
    for (int k = 0; k < 2 * K; ++k) {
        float tx, ty;
        shift(offs[k], &tx, &ty);
        const float th = turn_frames ? 0.012f * std::sin(1.1f * (float)offs[k] + 0.5f) : 0.f;
        const float s = turn_frames ? 1.f + 0.01f * std::sin(0.7f * (float)offs[k]) : 1.f;
        MakeFrame(tx, ty, th, s, &gbgra[(size_t)k + 1], &gpx[(size_t)k + 1]);
        a.w[k] = k < n_neighbors ? (float)(K + 1 - std::abs(offs[k])) / (float)(K + 1) : 0.f;
    }
    a.cur_w = 1.f;
    a.lw = W;
    a.lh = H;
    a.layer_x0 = a.layer_y0 = 0.f;
    a.origin_x = a.origin_y = 0;
    if (gate != Gate::None) {
        a.preset = 1;
        a.sig_check = 1;
        std::vector<float> ob;
        std::vector<mrd::PxF> op;
        if (gate == Gate::Match) {
            mrd::StabSigCompute(View(gpx[0]), W, H, 0, 0, a.sig);
        } else {
            MakeFrame(1.f, -2.f, 0.f, 1.f, &ob, &op, 1);  // a different clip entirely
            mrd::StabSigCompute(View(op), W, H, 0, 0, a.sig);
        }
    }

    // CPU reference.
    std::vector<mrd::PxF> cpu((size_t)W * H);
    mrd::StabSource got;
    {
        mrd::ConstView<mrd::PxF> fr[2 * K];
        for (int k = 0; k < 2 * K; ++k) fr[k] = View(gpx[(size_t)k + 1]);
        got = mrd::StabRender(View(gpx[0]), fr, mrd::View<mrd::PxF>{cpu.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, a);
    }
    const bool source_ok = got == expect;
    if (!source_ok) std::printf("    CPU source %d, expected %d\n", (int)got, (int)expect);

    // GPU: the effect's own dispatch code.
    PF_EffectWorld* src = NewGpuWorld(W, H, gbgra[0].data());
    PF_EffectWorld* dst = NewGpuWorld(W, H, nullptr);
    aegl::FrameSet fs;
    fs.n = 2 * K;
    for (int k = 0; k < 2 * K; ++k) {
        fs.world[k] = NewGpuWorld(W, H, gbgra[(size_t)k + 1].data());
        fs.origin_x[k] = fs.origin_y[k] = 0;
        fs.offset[k] = offs[k];
    }
    aegl::GpuCtx ctx;
    std::memset(&ctx, 0, sizeof(ctx));
    ctx.src = src;
    ctx.dst = dst;
    ctx.frames = &fs;
    Result res;
    g_dispatches = 0;
    const PF_Err err = aegl::RunStabGpu(ctx, a);
    res.dispatches = g_dispatches;
    if (err == PF_Err_NONE) {
        const float* g = (const float*)[BufferOf(dst) contents];
        res.out.assign(g, g + (size_t)W * H * 4);
        for (size_t i = 0; i < (size_t)W * H; ++i) {
            const float c4[4] = {cpu[i].blue, cpu[i].green, cpu[i].red, cpu[i].alpha};
            for (int ch = 0; ch < 4; ++ch) {
                const double e = std::fabs((double)g[i * 4 + ch] - (double)c4[ch]);
                if (!(e <= res.max_err)) res.max_err = std::isnan(e) ? 1e9 : e;
                res.moved = std::max(res.moved, std::fabs((double)g[i * 4 + ch] - (double)gbgra[0][i * 4 + (size_t)ch]));
            }
        }
    } else {
        res.max_err = 1e9;
    }
    res.ok = err == PF_Err_NONE && source_ok && res.max_err <= eps && (!must_move || res.moved > 0.02) &&
             (must_move || res.moved < 1e-6);
    std::printf("  %-52s max |gpu-cpu| = %.3g, moved %.3g, %d dispatches %s\n", name, res.max_err, res.moved, res.dispatches,
                res.ok ? "OK" : "FAIL");
    for (int k = 0; k < 2 * K; ++k) {
        [BufferOf(fs.world[k]) release];
        delete fs.world[k];
    }
    [BufferOf(src) release];
    delete src;
    [BufferOf(dst) release];
    delete dst;
    return res;
}

double MaxDiff(const std::vector<float>& a, const std::vector<float>& b) {
    double m = 0.0;
    if (a.size() != b.size()) return 1e9;
    for (size_t i = 0; i < a.size(); ++i) {
        const double e = std::fabs((double)a[i] - (double)b[i]);
        m = std::max(m, std::isnan(e) ? 1e9 : e);
    }
    return m;
}

// MrdStabSig on the device against mrd::StabSigCompute: the 16 codes, over a spread of pictures and offsets.
bool CheckSignatureParity() {
    bool ok = true;
    int exact = 0, total = 0, worst = 0;
    for (int variant = 0; variant < 6; ++variant) {
        std::vector<float> bgra;
        std::vector<mrd::PxF> px;
        MakeFrame(0.7f * (float)variant, -0.4f * (float)variant, 0.f, 1.f, &bgra, &px, variant % 3);
        if (variant == 4)  // a dark, low-contrast frame (codes near 0)
            for (size_t i = 0; i < bgra.size(); ++i)
                if (i % 4 != 3) bgra[i] *= 0.1f;
        if (variant == 5)  // a bright one (codes clamp at 15)
            for (size_t i = 0; i < bgra.size(); ++i)
                if (i % 4 != 3) bgra[i] = std::min(1.f, bgra[i] * 4.f);
        for (size_t i = 0; i < px.size(); ++i) {
            px[i].blue = bgra[i * 4];
            px[i].green = bgra[i * 4 + 1];
            px[i].red = bgra[i * 4 + 2];
        }
        uint8_t cpu[8];
        mrd::StabSigCompute(View(px), W, H, 0, 0, cpu);
        PF_EffectWorld* src = NewGpuWorld(W, H, bgra.data());
        PF_EffectWorld* g = nullptr;
        aegl::GpuCtx ctx;
        std::memset(&ctx, 0, sizeof(ctx));
        aegl::GpuCreateWorld(ctx, 16, 1, &g);
        mrd::MrdStabSigValues gv;
        gv.curPitch = W;
        gv.in16f = 0;
        gv.curW = W;
        gv.curH = H;
        gv.lw = W;
        gv.lh = H;
        gv.cx0 = 0;
        gv.cy0 = 0;
        aegl::GpuDispatch d = {"MrdStabSig", 16u, 1u, {src, g, nullptr, nullptr}, 2, &gv, sizeof(gv)};
        ok &= aegl::GpuRun(ctx, &d, 1) == PF_Err_NONE;
        const float* codes = (const float*)[BufferOf(g) contents];
        for (int cell = 0; cell < 16; ++cell) {
            const int c = (cpu[cell >> 1] >> ((cell & 1) * 4)) & 15;
            const int gcode = (int)(codes[cell * 4] + 0.5f);
            ++total;
            exact += gcode == c;
            worst = std::max(worst, std::abs(gcode - c));
        }
        // and the device's verdict on its own codes against the CPU's signature: the match rule is the CPU's
        [BufferOf(src) release];
        delete src;
        aegl::GpuDisposeWorld(ctx, g);
    }
    ok &= worst <= 1 && exact * 100 >= total * 97;
    std::printf("  signature codes, 6 pictures x 16 cells: %d / %d equal, worst difference %d %s\n", exact, total, worst,
                ok ? "OK" : "FAIL");
    return ok;
}

}  // namespace

int main() {
    @autoreleasepool {
        g_dev = MTLCreateSystemDefaultDevice();
        if (!g_dev) {
            std::printf("SKIP: no Metal device available\n");
            return 0;
        }
        g_queue = [g_dev newCommandQueue];

        NSString* source = [NSString
            stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\n%s", kMrdMetalSource];
        NSError* err = nil;
        id<MTLLibrary> lib = [g_dev newLibraryWithSource:source options:nil error:&err];
        if (!lib) {
            std::printf("FAIL: Metal compile: %s\n", err ? [[err localizedDescription] UTF8String] : "(no info)");
            return 1;
        }
        // Every kernel the effect registers (effects/stabilize/gpu.cpp kMetalKernelNames).
        const char* kNames[] = {"MrdStabSig", "MrdStabSad", "MrdStabPick", "MrdStabFit", "MrdStabApply"};
        for (const char* n : kNames) {
            id<MTLFunction> f = [lib newFunctionWithName:[NSString stringWithUTF8String:n]];
            if (!f) {
                std::printf("FAIL: kernel %s missing from the library\n", n);
                return 1;
            }
            NSError* perr = nil;
            id<MTLComputePipelineState> pso = [g_dev newComputePipelineStateWithFunction:f error:&perr];
            if (!pso) {
                std::printf("FAIL: pipeline state for %s: %s\n", n,
                            perr ? [[perr localizedDescription] UTF8String] : "(no info)");
                return 1;
            }
            g_pso[n] = pso;
        }
        std::printf("smoke_stabilize: %zu kernels compiled on %s, pipeline states created\n", g_pso.size(),
                    [[g_dev name] UTF8String]);

        const double kEps = 1e-4;
        bool all = true;
        auto base = [](int motion) {
            mrd::StabArgs a;
            a.r = 8;
            a.gx = 24;
            a.gy = 16;
            a.subpixel = 1;
            a.motion = motion;
            return a;
        };
        // ---- Live: the GPU matches the neighbor frames itself.
        {
            mrd::StabArgs a = base(1);
            all &= Compare("live v1, edges transparent", a, false, kEps).ok;
            a.edge = 4;
            a.zoom = 1.04f;
            all &= Compare("live v1, edges hold, zoom 104%", a, false, kEps).ok;
            a.subpixel = 0;
            a.amount = 0.6f;
            a.max_corr = 2.5f;
            all &= Compare("live v1, no subpixel, 60%, max 2.5 px", a, false, kEps).ok;
            mrd::StabArgs b = base(2);
            all &= Compare("live v2 (turn & scale)", b, true, kEps).ok;
            b.edge = 4;
            b.zoom = 1.03f;
            all &= Compare("live v2, edges hold, zoom 103%", b, true, kEps).ok;
        }
        // ---- Analyzed without the signature check: the path is written outright, no neighbour is read.
        {
            mrd::StabArgs a = base(1);
            a.preset = 1;
            a.pre_mx = 2.37f;
            a.pre_my = -1.41f;
            const Result r1 = Compare("analyzed v1 path, edges transparent", a, false, kEps, true, Gate::None, mrd::kStabPreset);
            all &= r1.ok;
            all &= r1.dispatches == 2;  // MrdStabFit + MrdStabApply: no search at all
            a.edge = 4;
            a.zoom = 1.05f;
            all &= Compare("analyzed v1 path, edges hold, zoom 105%", a, false, kEps, true, Gate::None, mrd::kStabPreset).ok;
            mrd::StabArgs b = base(2);
            b.preset = 1;
            b.pre_mx = -3.1f;
            b.pre_my = 0.8f;
            b.pre_a = 0.004f;
            b.pre_b = -0.006f;
            all &= Compare("analyzed v2 path (turn & scale)", b, true, kEps, true, Gate::None, mrd::kStabPreset).ok;
            b.edge = 4;
            b.zoom = 1.02f;
            all &= Compare("analyzed v2 path, edges hold, zoom 102%", b, true, kEps, true, Gate::None, mrd::kStabPreset).ok;
            mrd::StabArgs z = base(1);
            z.preset = 1;  // a zero path: the frame itself
            all &= Compare("analyzed, zero path (identity)", z, false, kEps, false, Gate::None, mrd::kStabPreset).ok;
        }
        // ---- Analyzed with the signature check on the device.
        {
            mrd::StabArgs a = base(1);
            a.preset = 1;
            a.pre_mx = 2.37f;
            a.pre_my = -1.41f;
            const Result match =
                Compare("analyzed + check, same picture: path used", a, false, kEps, true, Gate::Match, mrd::kStabPreset);
            all &= match.ok;
            mrd::StabArgs live = base(1);
            const Result lv = Compare("(live reference for the rejected case)", live, false, kEps);
            const Result rej =
                Compare("analyzed + check, another clip: matched live", a, false, kEps, true, Gate::Other, mrd::kStabPresetRejected);
            all &= rej.ok && lv.ok;
            // The rejected frame renders exactly as Live would (the stored path is not applied).
            const double d = MaxDiff(rej.out, lv.out);
            const bool same_as_live = d < 1e-6;
            std::printf("  rejected render == live render on the GPU: max diff %.3g %s\n", d, same_as_live ? "OK" : "FAIL");
            all &= same_as_live;
            // ... and differs from the path it was given (the gate really switched).
            all &= MaxDiff(rej.out, match.out) > 1e-3;
            mrd::StabArgs b = base(2);
            b.preset = 1;
            b.pre_mx = -3.1f;
            b.pre_my = 0.8f;
            b.pre_a = 0.004f;
            b.pre_b = -0.006f;
            all &= Compare("analyzed v2 + check, same picture", b, true, kEps, true, Gate::Match, mrd::kStabPreset).ok;
            all &= Compare("analyzed v2 + check, another clip", b, true, kEps, true, Gate::Other, mrd::kStabPresetRejected).ok;
            // Frames missing around the current one (the layer's first frames): the fallback uses what exists.
            all &= Compare("analyzed + check, another clip, 2 neighbours", a, false, kEps, true, Gate::Other,
                           mrd::kStabPresetRejected, 2).ok;
        }
        all &= CheckSignatureParity();
        std::printf("%s\n", all ? "PASSED" : "FAILED");
        return all ? 0 : 1;
    }
}
