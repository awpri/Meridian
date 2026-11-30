// smoke_dissolve: compiles dissolve's exact embedded kernel source on the
// local Metal device, runs the two-input dispatch (with and without B),
// compares vs mrd::DissolveRender.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for dissolve
#include "mrd/transition.h"
#include "mrd_kernel_values.h"

namespace {

float Pattern(int x, int y, int c, int which) {
    return (float)((x * (7 + which) + y * 13 + c * 31) % 79) / 78.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

bool RunConfig(id<MTLDevice> dev, id<MTLComputePipelineState> pso, id<MTLCommandQueue> queue,
               float mix, bool has_b) {
    const int W = 26, H = 14;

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

    mrd::DissolveArgs args;
    args.mix = mix;
    mrd::ConstView<mrd::PxF> bview{};
    if (has_b) bview = {cb.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))};
    mrd::DissolveRender(
        mrd::ConstView<mrd::PxF>{ca.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        bview, mrd::View<mrd::PxF>{cd.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        args);

    id<MTLBuffer> b_a = [dev newBufferWithBytes:sa.data()
                                         length:sa.size() * sizeof(float)
                                        options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_b = [dev newBufferWithBytes:sb.data()
                                         length:sb.size() * sizeof(float)
                                        options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_d = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                         options:MTLResourceStorageModeShared];

    mrd::MrdDissolveValues vals = {W, W, W, 0, W, H, W, H, W, H,
                                   0, 0, 0, 0, has_b ? 1 : 0, mix};

    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    MTLSize tpg = MTLSizeMake([pso threadExecutionWidth], 16, 1);
    [enc setComputePipelineState:pso];
    [enc setBuffer:b_a offset:0 atIndex:0];
    [enc setBuffer:(has_b ? b_b : b_a) offset:0 atIndex:1];  // placeholder bind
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
    const float kEps = 1e-6f;
    std::printf("  mix=%.2f hasB=%d: max |gpu-cpu| = %.3g %s\n", mix, has_b ? 1 : 0, max_err,
                max_err <= kEps ? "OK" : "FAIL");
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
        id<MTLFunction> fn = [lib newFunctionWithName:@"MrdDissolve"];
        NSError* perr = nil;
        id<MTLComputePipelineState> pso =
            fn ? [dev newComputePipelineStateWithFunction:fn error:&perr] : nil;
        if (!pso) {
            std::printf("FAIL: kernel/pipeline missing\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_dissolve: kernel compiled on %s\n", [[dev name] UTF8String]);

        bool ok = true;
        ok &= RunConfig(dev, pso, queue, 0.35f, true);
        ok &= RunConfig(dev, pso, queue, 0.5f, false);  // disconnected B path
        std::printf("%s\n", ok ? "PASSED" : "FAILED");
        return ok ? 0 : 1;
    }
}
