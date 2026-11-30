// smoke_sharpen: compiles sharpen's exact embedded kernel source on the local
// Metal device, runs the real 3-dispatch unsharp pipeline (shared blur pass ×2
// + combine), and compares against mrd::SharpenRender.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for sharpen
#include "mrd/sharpen.h"
#include "mrd_kernel_values.h"

namespace {

float Pattern(int x, int y, int c) {
    return (float)((x * 5 + y * 11 + c * 23) % 89) / 88.f;
}

NSUInteger DivUp(NSUInteger a, NSUInteger b) { return (a + b - 1) / b; }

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
        id<MTLFunction> f_blur = [lib newFunctionWithName:@"MrdBlurPass"];
        id<MTLFunction> f_comb = [lib newFunctionWithName:@"MrdSharpenCombine"];
        if (!f_blur || !f_comb) {
            std::printf("FAIL: kernel functions missing from library\n");
            return 1;
        }
        NSError* perr = nil;
        id<MTLComputePipelineState> p_blur = [dev newComputePipelineStateWithFunction:f_blur error:&perr];
        id<MTLComputePipelineState> p_comb = [dev newComputePipelineStateWithFunction:f_comb error:&perr];
        if (!p_blur || !p_comb) {
            std::printf("FAIL: pipeline state\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_sharpen: kernels compiled on %s\n", [[dev name] UTF8String]);

        const int W = 33, H = 17;
        const float amount = 1.3f, width = 5.f;
        const int rx = mrd::BlurSupportRadius(width, mrd::BlurFilter::Gauss);
        const int ry = rx;
        const int interH = H + 2 * ry;

        std::vector<float> src((size_t)W * H * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (int c = 0; c < 4; ++c) src[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c);

        // CPU reference (channel map: gpu x,y,z,w = cpu blue,green,red,alpha).
        std::vector<mrd::PxF> cpu_src((size_t)W * H), cpu_dst((size_t)W * H);
        for (size_t i = 0; i < cpu_src.size(); ++i) {
            cpu_src[i].blue = src[i * 4 + 0];
            cpu_src[i].green = src[i * 4 + 1];
            cpu_src[i].red = src[i * 4 + 2];
            cpu_src[i].alpha = src[i * 4 + 3];
        }
        mrd::SharpenArgs args;
        args.amount = amount;
        args.width_x = args.width_y = width;
        mrd::SharpenRender(
            mrd::ConstView<mrd::PxF>{cpu_src.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
            mrd::View<mrd::PxF>{cpu_dst.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))}, args);

        // GPU: replicate effects/sharpen/gpu.cpp's three dispatches.
        id<MTLBuffer> b_src = [dev newBufferWithBytes:src.data()
                                               length:src.size() * sizeof(float)
                                              options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_inter = [dev newBufferWithLength:(NSUInteger)W * interH * 16
                                                 options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_blur = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                                options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_dst = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                               options:MTLResourceStorageModeShared];

        mrd::MrdBlurPassValues hp = {W, W, 0, W, H, W, interH, 0, -ry, 1, rx,
                                     (int)mrd::BlurFilter::Gauss, (int)mrd::EdgeMode::HoldFrame,
                                     width, 0, W};
        mrd::MrdBlurPassValues vp = {W, W, 0, W, interH, W, H, 0, ry, 0, ry,
                                     (int)mrd::BlurFilter::Gauss, (int)mrd::EdgeMode::HoldFrame,
                                     width, 0, H};
        mrd::MrdSharpenCombineValues cp = {W, W, W, 0, W, H, 0, 0, amount};

        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
        MTLSize tpg = MTLSizeMake([p_blur threadExecutionWidth], 16, 1);

        [enc setComputePipelineState:p_blur];
        [enc setBuffer:b_src offset:0 atIndex:0];
        [enc setBuffer:b_inter offset:0 atIndex:1];
        [enc setBytes:&hp length:sizeof(hp) atIndex:2];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(interH, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc setBuffer:b_inter offset:0 atIndex:0];
        [enc setBuffer:b_blur offset:0 atIndex:1];
        [enc setBytes:&vp length:sizeof(vp) atIndex:2];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(H, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc setComputePipelineState:p_comb];
        [enc setBuffer:b_src offset:0 atIndex:0];
        [enc setBuffer:b_blur offset:0 atIndex:1];
        [enc setBuffer:b_dst offset:0 atIndex:2];
        [enc setBytes:&cp length:sizeof(cp) atIndex:3];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(H, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        if ([cmd error]) {
            std::printf("FAIL: command buffer error\n");
            return 1;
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
        const float kEps = 1e-4f;
        std::printf("  amount=%.2f radius=%.1f: max |gpu-cpu| = %.3g %s\n", amount, width,
                    max_err, max_err <= kEps ? "OK" : "FAIL");
        std::printf("%s\n", max_err <= kEps ? "PASSED" : "FAILED");
        return max_err <= kEps ? 0 : 1;
    }
}
