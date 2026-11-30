// metal_smoke: INF-06 seed — compiles the exact embedded kernel source a user's
// AE would compile at GPU_DEVICE_SETUP, runs the real two-pass blur dispatch on
// this machine's Metal device, and compares against the CPU reference path.
// Catches kernel syntax/semantics errors without needing After Effects.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for blur_gauss
#include "mrd/blur.h"
#include "mrd_kernel_values.h"

namespace {

using BlurPassValues = mrd::MrdBlurPassValues;  // ABI pinned in core/kernels

int g_fails = 0;

float Pattern(int x, int y, int c) {
    return (float)((x * 7 + y * 13 + c * 29) % 97) / 96.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

bool RunConfig(id<MTLDevice> dev, id<MTLComputePipelineState> pso, id<MTLCommandQueue> queue,
               float wx, float wy, mrd::BlurFilter filter, mrd::EdgeMode edge) {
    const int W = 33, H = 17;
    const int rx = mrd::BlurSupportRadius(wx, filter);
    const int ry = mrd::BlurSupportRadius(wy, filter);
    const int interH = H + 2 * ry;

    // Source data; GPU float4 channel c maps to (blue,green,red,alpha) on CPU.
    std::vector<float> src((size_t)W * H * 4);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (int c = 0; c < 4; ++c) src[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c);

    // CPU reference.
    std::vector<mrd::PxF> cpu_src((size_t)W * H), cpu_dst((size_t)W * H);
    for (size_t i = 0; i < cpu_src.size(); ++i) {
        cpu_src[i].blue = src[i * 4 + 0];
        cpu_src[i].green = src[i * 4 + 1];
        cpu_src[i].red = src[i * 4 + 2];
        cpu_src[i].alpha = src[i * 4 + 3];
    }
    mrd::BlurArgs args;
    args.width_x = wx;
    args.width_y = wy;
    args.filter = filter;
    args.edge = edge;
    mrd::BlurRender(
        mrd::ConstView<mrd::PxF>{cpu_src.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
        mrd::View<mrd::PxF>{cpu_dst.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, args);

    // GPU: replicate effects/blur_gauss/gpu.cpp's two passes.
    id<MTLBuffer> b_src = [dev newBufferWithBytes:src.data()
                                           length:src.size() * sizeof(float)
                                          options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_inter = [dev newBufferWithLength:(NSUInteger)W * interH * 16
                                             options:MTLResourceStorageModeShared];
    id<MTLBuffer> b_dst = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                           options:MTLResourceStorageModeShared];

    BlurPassValues hp = {W, W, 0, W, H, W, interH, 0, -ry, 1, rx, (int)filter, (int)edge, wx,
                         0, W};
    BlurPassValues vp = {W, W, 0, W, interH, W, H, 0, ry, 0, ry, (int)filter, (int)edge, wy,
                         0, H};

    id<MTLCommandBuffer> cmd = [queue commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
    MTLSize tpg = MTLSizeMake([pso threadExecutionWidth], 16, 1);

    [enc setComputePipelineState:pso];
    [enc setBuffer:b_src offset:0 atIndex:0];
    [enc setBuffer:b_inter offset:0 atIndex:1];
    [enc setBytes:&hp length:sizeof(hp) atIndex:2];
    [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(interH, tpg.height), 1)
        threadsPerThreadgroup:tpg];

    [enc setBuffer:b_inter offset:0 atIndex:0];
    [enc setBuffer:b_dst offset:0 atIndex:1];
    [enc setBytes:&vp length:sizeof(vp) atIndex:2];
    [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(H, tpg.height), 1)
        threadsPerThreadgroup:tpg];

    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    if ([cmd error]) {
        std::printf("FAIL: command buffer error: %s\n",
                    [[[cmd error] localizedDescription] UTF8String]);
        return false;
    }

    // Compare (channel-mapped), tolerance covers exp() ULP differences.
    const float* gpu = (const float*)[b_dst contents];
    float max_err = 0.f;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const size_t i = (size_t)y * W + x;
            const mrd::PxF& c = cpu_dst[i];
            const float cpu_ch[4] = {c.blue, c.green, c.red, c.alpha};
            for (int ch = 0; ch < 4; ++ch) {
                const float e = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
                if (e > max_err) max_err = e;
            }
        }
    }
    const float kEps = 1e-4f;
    std::printf("  config wx=%.1f wy=%.1f filter=%d edge=%d: max |gpu-cpu| = %.3g %s\n",
                wx, wy, (int)filter, (int)edge, max_err, max_err <= kEps ? "OK" : "FAIL");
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

        // Exactly what aegl/gpu_metal.mm feeds newLibraryWithSource in AE.
        NSString* source = [NSString
            stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\n%s", kMrdMetalSource];
        NSError* err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:source options:nil error:&err];
        if (!lib) {
            std::printf("FAIL: Metal compile of embedded kernel source:\n%s\n",
                        err ? [[err localizedDescription] UTF8String] : "(no error info)");
            return 1;
        }
        if (err) {
            std::printf("note: Metal compile warnings:\n%s\n", [[err localizedDescription] UTF8String]);
        }

        id<MTLFunction> fn = [lib newFunctionWithName:@"MrdBlurPass"];
        if (!fn) {
            std::printf("FAIL: kernel MrdBlurPass not found in compiled library\n");
            return 1;
        }
        NSError* perr = nil;
        id<MTLComputePipelineState> pso = [dev newComputePipelineStateWithFunction:fn error:&perr];
        if (!pso) {
            std::printf("FAIL: pipeline state: %s\n",
                        perr ? [[perr localizedDescription] UTF8String] : "(no error info)");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];

        std::printf("metal_smoke: kernel compiled on %s\n", [[dev name] UTF8String]);
        bool ok = true;
        ok &= RunConfig(dev, pso, queue, 6.f, 4.f, mrd::BlurFilter::Gauss, mrd::EdgeMode::Repeat);
        ok &= RunConfig(dev, pso, queue, 9.f, 9.f, mrd::BlurFilter::Gauss, mrd::EdgeMode::Transparent);
        ok &= RunConfig(dev, pso, queue, 8.f, 8.f, mrd::BlurFilter::Gauss, mrd::EdgeMode::HoldFrame);
        ok &= RunConfig(dev, pso, queue, 5.f, 0.f, mrd::BlurFilter::Tri, mrd::EdgeMode::Repeat);
        ok &= RunConfig(dev, pso, queue, 0.f, 7.f, mrd::BlurFilter::Box, mrd::EdgeMode::Transparent);
        ok &= RunConfig(dev, pso, queue, 0.f, 0.f, mrd::BlurFilter::Gauss, mrd::EdgeMode::Repeat);

        std::printf("%s\n", ok && !g_fails ? "PASSED" : "FAILED");
        return ok && !g_fails ? 0 : 1;
    }
}
