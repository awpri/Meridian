// smoke_wipe_line: compiles wipe_line's exact embedded kernel source on the
// local Metal device and checks GPU-vs-CPU parity for the directional field.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for wipe_line
#include "mrd/transition.h"
#include "mrd_kernel_values.h"
#include "wipe_edge_testset.h"

namespace {

float Pattern(int x, int y, int c, int which) {
    return (float)((x * (11 + which) + y * 7 + c * 19) % 67) / 66.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

bool RunConfig(id<MTLDevice> dev, id<MTLComputePipelineState> pso, id<MTLCommandQueue> queue,
               float angle_deg, float progress, float softness, bool invert, int edge_set) {
    const int W = 30, H = 18;

    std::vector<float> sa((size_t)W * H * 4), sb((size_t)W * H * 4);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (int c = 0; c < 4; ++c) {
                sa[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 0);
                sb[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c, 1);
            }

    auto to_pxf = [&](const std::vector<float>& s, std::vector<mrd::PxF>& out) {
        out.resize((size_t)W * H);
        for (size_t i = 0; i < out.size(); ++i) {
            out[i].blue = s[i * 4 + 0];
            out[i].green = s[i * 4 + 1];
            out[i].red = s[i * 4 + 2];
            out[i].alpha = s[i * 4 + 3];
        }
    };
    std::vector<mrd::PxF> ca, cb, cd((size_t)W * H);
    to_pxf(sa, ca);
    to_pxf(sb, cb);

    // Field precompute matching the effect's Decode (frame = W x H here).
    mrd::LineWipeArgs args;
    args.e = wipe_edge_test::Set(edge_set, (float)W, (float)H);
    args.progress = progress;
    args.softness = softness;
    args.invert = invert;
    const float rad = angle_deg * 0.01745329251994f;
    args.dx = std::sin(rad);
    args.dy = std::cos(rad);
    float pmin = 0.f, pmax = 0.f;
    const float xs[2] = {0.f, (float)W}, ys[2] = {0.f, (float)H};
    bool first = true;
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) {
            const float p = xs[i] * args.dx + ys[j] * args.dy;
            if (first || p < pmin) pmin = p;
            if (first || p > pmax) pmax = p;
            first = false;
        }
    args.proj_min = pmin;
    args.inv_proj_range = 1.f / (pmax - pmin);

    mrd::LineWipeRender(
        mrd::ConstView<mrd::PxF>{ca.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        mrd::ConstView<mrd::PxF>{cb.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        mrd::View<mrd::PxF>{cd.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, args);

    id<MTLBuffer> b_a = [dev newBufferWithBytes:sa.data()
                                         length:sa.size() * sizeof(float)
                                        options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_b = [dev newBufferWithBytes:sb.data()
                                         length:sb.size() * sizeof(float)
                                        options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_d = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                         options:MTLResourceStorageModeShared];

    mrd::MrdLineWipeValues vals = {W, W, W, 0, W, H, W, H, W, H,
                                   0, 0, 0, 0, 1,
                                   args.layer_x0, args.layer_y0, args.dx, args.dy,
                                   args.proj_min, args.inv_proj_range,
                                   progress, softness, invert ? 1 : 0,
                                     wipe_edge_test::Values(args.e)};

    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    MTLSize tpg = MTLSizeMake([pso threadExecutionWidth], 16, 1);
    [enc setComputePipelineState:pso];
    [enc setBuffer:b_a offset:0 atIndex:0];
    [enc setBuffer:b_b offset:0 atIndex:1];
    [enc setBuffer:b_d offset:0 atIndex:2];
    [enc setBytes:&vals length:sizeof(vals) atIndex:3];
    [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(H, tpg.height), 1)
        threadsPerThreadgroup:tpg];
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if ([cmd error]) {
        std::printf("FAIL: command buffer error\n");
        return false;
    }

    const float* gpu = (const float*)[b_d contents];
    float max_err = 0.f;
    for (size_t i = 0; i < (size_t)W * H; ++i) {
        const mrd::PxF& c = cd[i];
        const float cpu_ch[4] = {c.blue, c.green, c.red, c.alpha};
        for (int ch = 0; ch < 4; ++ch) {
            const float e = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
            if (e > max_err) max_err = e;
        }
    }
    const float kEps = wipe_edge_test::Eps(edge_set, 1e-5f);
    std::printf("  edge set %d angle=%.0f p=%.2f soft=%.2f inv=%d: max |gpu-cpu| = %.3g %s\n", edge_set, angle_deg,
                progress, softness, invert ? 1 : 0, max_err, max_err <= kEps ? "OK" : "FAIL");
    return max_err <= kEps;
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
        id<MTLFunction> fn = [lib newFunctionWithName:@"MrdLineWipe"];
        NSError* perr = nil;
        id<MTLComputePipelineState> pso =
            fn ? [dev newComputePipelineStateWithFunction:fn error:&perr] : nil;
        if (!pso) {
            std::printf("FAIL: kernel/pipeline missing\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_wipe_line: kernel compiled on %s\n", [[dev name] UTF8String]);

        bool ok = true;
        for (int set = 0; set < wipe_edge_test::kSets; ++set) {
            ok &= RunConfig(dev, pso, queue, 0.f, 0.5f, 0.12f, false, set);
            ok &= RunConfig(dev, pso, queue, 65.f, 0.3f, 0.f, true, set);   // hard edge, inverted
        }
        std::printf("%s\n", ok ? "PASSED" : "FAILED");
        return ok ? 0 : 1;
    }
}
