// smoke_gradient_stops: compiles gradient_stops' exact embedded kernel source on
// the local Metal device, runs the single MrdGradStops dispatch (up to 16 RGBA
// stops, every shape / repeat / interpolation) and compares it with
// mrd::GradStopsRender, pixel for pixel; also builds a pipeline state, so a
// kernel that compiles but cannot be instantiated (register / argument limits
// of the 101-value struct) fails here and not in After Effects.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for gradient_stops
#include "mrd/gradstops.h"
#include "mrd/gradstops_render.h"
#include "mrd_kernel_values.h"

namespace {

float Pattern(int x, int y, int c) {
    return (float)((x * 3 + y * 11 + c * 29) % 73) / 72.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

struct Config {
    const char* name;
    int shape, repeat, smooth;
    float opacity, dither;
    int n_stops;     // random stops (alpha too), or 1 / 2
    bool opaque_stops;
};

mrd::GradStops MakeStops(int n, bool opaque, unsigned seed) {
    mrd::GradStops g;
    g.n = n;
    unsigned s = seed;
    auto rnd = [&s]() {
        s = s * 1664525u + 1013904223u;
        return (float)((s >> 8) & 0xFFFF) / 65535.f;
    };
    for (int i = 0; i < n; ++i) {
        g.s[i].pos = n == 1 ? 0.4f : (float)i / (float)(n - 1) + (i > 0 && i + 1 < n ? 0.3f * (rnd() - 0.5f) / (float)n : 0.f);
        g.s[i].r = rnd();
        g.s[i].g = rnd();
        g.s[i].b = rnd();
        g.s[i].a = opaque ? 1.f : rnd();
    }
    if (n >= 4) g.s[2].pos = g.s[3].pos;  // a hard edge in the middle
    mrd::GradNormalize(g);
    return g;
}

bool RunConfig(id<MTLDevice> dev, id<MTLComputePipelineState> pso, id<MTLCommandQueue> queue, const Config& cfg) {
    const int W = 41, H = 23;
    std::vector<float> src((size_t)W * H * 4);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (int c = 0; c < 4; ++c) src[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c);  // BGRA, straight

    std::vector<mrd::PxF> cpu_src((size_t)W * H), cpu_dst((size_t)W * H);
    for (size_t i = 0; i < cpu_src.size(); ++i) {
        cpu_src[i].blue = src[i * 4 + 0];
        cpu_src[i].green = src[i * 4 + 1];
        cpu_src[i].red = src[i * 4 + 2];
        cpu_src[i].alpha = src[i * 4 + 3];
    }
    mrd::GradStopsArgs a;
    a.shape = cfg.shape;
    a.repeat = cfg.repeat;
    a.smooth = cfg.smooth;
    a.sx = 6.5f;
    a.sy = 5.5f;
    a.ex = 33.5f;
    a.ey = 14.75f;  // no pixel centre lies exactly on the end direction: the angular seam (t wraps 0 <-> 1
                    // there) is the one place CPU and device atan2 may legitimately disagree by a whole colour
    a.opacity = cfg.opacity;
    a.dither = cfg.dither;
    a.stops = MakeStops(cfg.n_stops, cfg.opaque_stops, 1234u + (unsigned)cfg.shape * 7u);
    a.layer_x0 = 0.f;
    a.layer_y0 = 0.f;
    mrd::GradStopsRender(
        mrd::ConstView<mrd::PxF>{cpu_src.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        mrd::View<mrd::PxF>{cpu_dst.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, a);

    id<MTLBuffer> b_src = [dev newBufferWithBytes:src.data()
                                           length:src.size() * sizeof(float)
                                          options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_dst = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                           options:MTLResourceStorageModeShared];

    mrd::MrdGradStopsValues v;
    v.srcPitch = W;
    v.dstPitch = W;
    v.in16f = 0;
    v.srcW = W;
    v.srcH = H;
    v.dstW = W;
    v.dstH = H;
    v.offX = 0;
    v.offY = 0;
    v.shape = a.shape;
    v.repeat = a.repeat;
    v.smooth = a.smooth;
    v.n = a.stops.n;
    v.layerX0 = a.layer_x0;
    v.layerY0 = a.layer_y0;
    v.sx = a.sx;
    v.sy = a.sy;
    v.ex = a.ex;
    v.ey = a.ey;
    v.opacity = a.opacity;
    v.dither = a.dither;
    for (int k = 0; k < mrd::kMaxGradStops; ++k) {
        v.st[k][0] = a.stops.s[k].pos;
        v.st[k][1] = a.stops.s[k].r;
        v.st[k][2] = a.stops.s[k].g;
        v.st[k][3] = a.stops.s[k].b;
        v.st[k][4] = a.stops.s[k].a;
    }

    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    MTLSize tpg = MTLSizeMake([pso threadExecutionWidth], 16, 1);
    [enc setComputePipelineState:pso];
    [enc setBuffer:b_src offset:0 atIndex:0];
    [enc setBuffer:b_dst offset:0 atIndex:1];
    [enc setBytes:&v length:sizeof(v) atIndex:2];
    [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(H, tpg.height), 1)
        threadsPerThreadgroup:tpg];
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if ([cmd error]) {
        std::printf("FAIL: command buffer error\n");
        return false;
    }

    const float* gpu = (const float*)[b_dst contents];
    float max_err = 0.f;
    size_t over = 0;
    const float kEps = 5e-5f;  // device sqrt / atan2 / division ulps (the manifest's gpu_eps)
    for (size_t i = 0; i < (size_t)W * H; ++i) {
        const mrd::PxF& c = cpu_dst[i];
        const float cpu_ch[4] = {c.blue, c.green, c.red, c.alpha};
        for (int ch = 0; ch < 4; ++ch) {
            const float e = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
            if (e > max_err) max_err = e;
            if (e > kEps) {
                if (++over <= 3) {
                    std::printf("    pixel (%zu, %zu) channel %d: gpu %.6f cpu %.6f\n", i % (size_t)W, i / (size_t)W, ch,
                                gpu[i * 4 + ch], cpu_ch[ch]);
                }
            }
        }
    }
    // A pixel exactly on a stop / repeat seam may pick the neighbouring segment (one ulp of t):
    // allow a vanishing fraction over the tolerance, like the Linux rig's gpu_outlier_frac.
    const bool ok = (double)over <= 0.001 * (double)W * H * 4.0;
    std::printf("  %-34s n=%2d: max |gpu-cpu| = %.3g, %zu over %.0e %s\n", cfg.name, a.stops.n, max_err, over,
                (double)kEps, ok ? "OK" : "FAIL");
    return ok;
}

}  // namespace

int main() {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) {
            std::printf("SKIP: no Metal device available\n");
            return 0;
        }
        NSString* source = [NSString
            stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\n%s", kMrdMetalSource];
        NSError* err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:source options:nil error:&err];
        if (!lib) {
            std::printf("FAIL: Metal compile: %s\n",
                        err ? [[err localizedDescription] UTF8String] : "(no info)");
            return 1;
        }
        id<MTLFunction> fn = [lib newFunctionWithName:@"MrdGradStops"];
        if (!fn) {
            std::printf("FAIL: kernel MrdGradStops missing\n");
            return 1;
        }
        NSError* perr = nil;
        id<MTLComputePipelineState> pso = [dev newComputePipelineStateWithFunction:fn error:&perr];
        if (!pso) {
            std::printf("FAIL: pipeline state: %s\n", perr ? [[perr localizedDescription] UTF8String] : "(no info)");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_gradient_stops: kernel compiled on %s\n", [[dev name] UTF8String]);

        const Config configs[] = {
            {"linear, 5 opaque stops", 1, 0, 0, 1.f, 0.f, 5, true},
            {"linear smooth, 16 stops with alpha", 1, 0, 1, 1.f, 0.f, 16, false},
            {"radial repeat, 7 stops, opacity .6", 2, 1, 0, 0.6f, 0.f, 7, false},
            {"angular mirror smooth, 3 stops", 3, 2, 1, 1.f, 0.f, 3, false},
            {"reflected, 2 stops, dither", 4, 0, 0, 1.f, 0.04f, 2, true},
            {"diamond repeat, 12 stops, dither", 5, 1, 1, 0.8f, 0.03f, 12, false},
            {"one stop (flat colour)", 1, 0, 0, 1.f, 0.f, 1, false},
            {"opacity 0 (the source)", 1, 0, 0, 0.f, 0.f, 4, false},
        };
        bool ok = true;
        for (const Config& c : configs) ok &= RunConfig(dev, pso, queue, c);
        std::printf("%s\n", ok ? "PASSED" : "FAILED");
        return ok ? 0 : 1;
    }
}
