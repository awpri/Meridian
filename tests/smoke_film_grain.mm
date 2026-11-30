// smoke_film_grain: compiles film_grain's exact embedded kernel source on the
// local Metal device and checks GPU-vs-CPU parity. The noise is 32-bit integer
// hashing on both sides, so parity should be essentially bit-exact.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for film_grain
#include "mrd/grain.h"
#include "mrd_kernel_values.h"

namespace {

float Pattern(int x, int y, int c) {
    return (float)((x * 9 + y * 4 + c * 27) % 59) / 58.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

bool RunConfig(id<MTLDevice> dev, id<MTLComputePipelineState> pso, id<MTLCommandQueue> queue,
               float amount, float size, bool mono, uint32_t salt) {
    const int W = 31, H = 15;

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
    mrd::GrainArgs args;
    args.amount = amount;
    args.size = size;
    args.mono = mono;
    args.salt = salt;
    mrd::GrainRender(
        mrd::ConstView<mrd::PxF>{cpu_src.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        mrd::View<mrd::PxF>{cpu_dst.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, args);

    id<MTLBuffer> b_src = [dev newBufferWithBytes:src.data()
                                           length:src.size() * sizeof(float)
                                          options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_dst = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                           options:MTLResourceStorageModeShared];

    mrd::MrdFilmGrainValues vals = {W, W, 0, W, H, 0, 0,
                                    args.layer_x0, args.layer_y0, args.inv_dsx, args.inv_dsy,
                                    amount, size, mono ? 1 : 0, (int)salt};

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
    const float kEps = 1e-6f;  // integer-hash noise: expect bit-level agreement
    std::printf("  amt=%.2f size=%.2f mono=%d salt=%u: max |gpu-cpu| = %.3g %s\n", amount,
                size, mono ? 1 : 0, salt, max_err, max_err <= kEps ? "OK" : "FAIL");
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
        id<MTLFunction> fn = [lib newFunctionWithName:@"MrdFilmGrain"];
        if (!fn) {
            std::printf("FAIL: kernel MrdFilmGrain missing\n");
            return 1;
        }
        NSError* perr = nil;
        id<MTLComputePipelineState> pso = [dev newComputePipelineStateWithFunction:fn error:&perr];
        if (!pso) {
            std::printf("FAIL: pipeline state\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_film_grain: kernel compiled on %s\n", [[dev name] UTF8String]);

        bool ok = true;
        ok &= RunConfig(dev, pso, queue, 0.4f, 1.f, true, 0);          // mono, per-pixel
        ok &= RunConfig(dev, pso, queue, 0.25f, 2.5f, false, 12345u);  // color, soft cells
        ok &= RunConfig(dev, pso, queue, 0.4f, 1.f, true, 9973u);      // frame-1 salt
        std::printf("%s\n", ok ? "PASSED" : "FAILED");
        return ok ? 0 : 1;
    }
}
