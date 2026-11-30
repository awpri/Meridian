// smoke_threshold: compiles threshold's exact embedded kernel source on the
// local Metal device, runs the single point dispatch, compares vs CPU.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for threshold
#include "mrd/pointops.h"
#include "mrd_kernel_values.h"

namespace {

float Pattern(int x, int y, int c) {
    return (float)((x * 3 + y * 17 + c * 31) % 101) / 100.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

bool RunConfig(id<MTLDevice> dev, id<MTLComputePipelineState> pso, id<MTLCommandQueue> queue,
               float level, float softness, bool invert) {
    const int W = 29, H = 13;

    std::vector<float> src((size_t)W * H * 4);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (int c = 0; c < 4; ++c) src[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c);

    std::vector<mrd::PxF> cpu_src((size_t)W * H), cpu_dst((size_t)W * H);
    for (size_t i = 0; i < cpu_src.size(); ++i) {
        cpu_src[i].blue = src[i * 4 + 0];
        cpu_src[i].green = src[i * 4 + 1];
        cpu_src[i].red = src[i * 4 + 2];
        cpu_src[i].alpha = src[i * 4 + 3];
    }
    mrd::ThresholdArgs args;
    args.level = level;
    args.softness = softness;
    args.invert = invert;
    mrd::ThresholdRender(
        mrd::ConstView<mrd::PxF>{cpu_src.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        mrd::View<mrd::PxF>{cpu_dst.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, args);

    id<MTLBuffer> b_src = [dev newBufferWithBytes:src.data()
                                           length:src.size() * sizeof(float)
                                          options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_dst = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                           options:MTLResourceStorageModeShared];

    mrd::MrdThresholdValues vals = {W, W, 0, W, H, 0, 0, level, softness, invert ? 1 : 0};

    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    MTLSize tpg = MTLSizeMake([pso threadExecutionWidth], 16, 1);
    [enc setComputePipelineState:pso];
    [enc setBuffer:b_src offset:0 atIndex:0];
    [enc setBuffer:b_dst offset:0 atIndex:1];
    [enc setBytes:&vals length:sizeof(vals) atIndex:2];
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
    for (size_t i = 0; i < (size_t)W * H; ++i) {
        const mrd::PxF& c = cpu_dst[i];
        const float cpu_ch[4] = {c.blue, c.green, c.red, c.alpha};
        for (int ch = 0; ch < 4; ++ch) {
            const float e = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
            if (e > max_err) max_err = e;
        }
    }
    const float kEps = 1e-5f;
    std::printf("  level=%.2f soft=%.2f invert=%d: max |gpu-cpu| = %.3g %s\n", level, softness,
                invert ? 1 : 0, max_err, max_err <= kEps ? "OK" : "FAIL");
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
        id<MTLFunction> fn = [lib newFunctionWithName:@"MrdThreshold"];
        if (!fn) {
            std::printf("FAIL: kernel MrdThreshold missing\n");
            return 1;
        }
        NSError* perr = nil;
        id<MTLComputePipelineState> pso = [dev newComputePipelineStateWithFunction:fn error:&perr];
        if (!pso) {
            std::printf("FAIL: pipeline state\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_threshold: kernel compiled on %s\n", [[dev name] UTF8String]);

        bool ok = true;
        ok &= RunConfig(dev, pso, queue, 0.5f, 0.f, false);   // hard step
        ok &= RunConfig(dev, pso, queue, 0.4f, 0.15f, false); // soft ramp
        ok &= RunConfig(dev, pso, queue, 0.6f, 0.05f, true);  // inverted
        std::printf("%s\n", ok ? "PASSED" : "FAILED");
        return ok ? 0 : 1;
    }
}
