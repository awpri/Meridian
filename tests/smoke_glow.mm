// smoke_glow: compiles glow's exact embedded kernel source on the local Metal
// device, runs the real 4-dispatch pipeline (extract, shared blur H/V,
// composite) over an EXPANDED output rect (origin -r) so the bounds-growing
// guard is exercised, and compares against mrd::GlowRender.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for glow
#include "mrd/blur.h"
#include "mrd/glow.h"
#include "mrd_kernel_values.h"

namespace {

float Pattern(int x, int y, int c) {
    // Mostly dark with a bright block so the threshold has something to bite.
    float v = (float)((x * 11 + y * 3 + c * 17) % 61) / 200.f;
    if (x >= 10 && x < 15 && y >= 4 && y < 8 && c < 3) v = 0.95f;
    if (c == 3) v = 1.f;  // opaque alpha
    return v;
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
        id<MTLFunction> f_ext = [lib newFunctionWithName:@"MrdGlowExtract"];
        id<MTLFunction> f_blur = [lib newFunctionWithName:@"MrdBlurPass"];
        id<MTLFunction> f_comp = [lib newFunctionWithName:@"MrdGlowComp"];
        if (!f_ext || !f_blur || !f_comp) {
            std::printf("FAIL: kernel functions missing\n");
            return 1;
        }
        NSError* perr = nil;
        id<MTLComputePipelineState> p_ext = [dev newComputePipelineStateWithFunction:f_ext error:&perr];
        id<MTLComputePipelineState> p_blur = [dev newComputePipelineStateWithFunction:f_blur error:&perr];
        id<MTLComputePipelineState> p_comp = [dev newComputePipelineStateWithFunction:f_comp error:&perr];
        if (!p_ext || !p_blur || !p_comp) {
            std::printf("FAIL: pipeline state\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_glow: kernels compiled on %s\n", [[dev name] UTF8String]);

        const int W = 27, H = 13;
        const float threshold = 0.5f, width = 4.f, intensity = 1.6f;
        const int r = mrd::BlurSupportRadius(width, mrd::BlurFilter::Gauss);  // 6
        const int DW = W + 2 * r, DH = H + 2 * r;                             // expanded output
        const int interH = DH + 2 * r;

        std::vector<float> src((size_t)W * H * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (int c = 0; c < 4; ++c) src[((size_t)y * W + x) * 4 + c] = Pattern(x, y, c);

        std::vector<mrd::PxF> cpu_src((size_t)W * H), cpu_dst((size_t)DW * DH);
        for (size_t i = 0; i < cpu_src.size(); ++i) {
            cpu_src[i].blue = src[i * 4 + 0];
            cpu_src[i].green = src[i * 4 + 1];
            cpu_src[i].red = src[i * 4 + 2];
            cpu_src[i].alpha = src[i * 4 + 3];
        }
        mrd::GlowArgs args;
        args.threshold = threshold;
        args.width_x = args.width_y = width;
        args.intensity = intensity;
        args.mode = mrd::GlowMode::Add;
        args.origin_x = -r;
        args.origin_y = -r;
        mrd::GlowRender(
            mrd::ConstView<mrd::PxF>{cpu_src.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
            mrd::View<mrd::PxF>{cpu_dst.data(), DW, DH, (std::ptrdiff_t)(DW * sizeof(mrd::PxF))},
            args);

        id<MTLBuffer> b_src = [dev newBufferWithBytes:src.data()
                                               length:src.size() * sizeof(float)
                                              options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_hi = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                              options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_inter = [dev newBufferWithLength:(NSUInteger)DW * interH * 16
                                                 options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_glow = [dev newBufferWithLength:(NSUInteger)DW * DH * 16
                                                options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_dst = [dev newBufferWithLength:(NSUInteger)DW * DH * 16
                                               options:MTLResourceStorageModeShared];

        mrd::MrdGlowExtractValues ev = {W, W, 0, W, H, threshold};
        mrd::MrdBlurPassValues hp = {W, DW, 0, W, H, DW, interH, -r, -r - r, 1, r,
                                     (int)mrd::BlurFilter::Gauss, (int)mrd::EdgeMode::Transparent,
                                     width, -r, W};
        mrd::MrdBlurPassValues vp = {DW, DW, 0, DW, interH, DW, DH, 0, r, 0, r,
                                     (int)mrd::BlurFilter::Gauss, (int)mrd::EdgeMode::Transparent,
                                     width, -r, H};
        mrd::MrdGlowCompValues cp = {W, DW, DW, 0, DW, DH, -r, -r, W, H, intensity, 1};

        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
        MTLSize tpg = MTLSizeMake([p_blur threadExecutionWidth], 16, 1);

        [enc setComputePipelineState:p_ext];
        [enc setBuffer:b_src offset:0 atIndex:0];
        [enc setBuffer:b_hi offset:0 atIndex:1];
        [enc setBytes:&ev length:sizeof(ev) atIndex:2];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(H, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc setComputePipelineState:p_blur];
        [enc setBuffer:b_hi offset:0 atIndex:0];
        [enc setBuffer:b_inter offset:0 atIndex:1];
        [enc setBytes:&hp length:sizeof(hp) atIndex:2];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(DW, tpg.width), DivUp(interH, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc setBuffer:b_inter offset:0 atIndex:0];
        [enc setBuffer:b_glow offset:0 atIndex:1];
        [enc setBytes:&vp length:sizeof(vp) atIndex:2];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(DW, tpg.width), DivUp(DH, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc setComputePipelineState:p_comp];
        [enc setBuffer:b_src offset:0 atIndex:0];
        [enc setBuffer:b_glow offset:0 atIndex:1];
        [enc setBuffer:b_dst offset:0 atIndex:2];
        [enc setBytes:&cp length:sizeof(cp) atIndex:3];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(DW, tpg.width), DivUp(DH, tpg.height), 1)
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
        for (size_t i = 0; i < (size_t)DW * DH; ++i) {
            const mrd::PxF& c = cpu_dst[i];
            const float cpu_ch[4] = {c.blue, c.green, c.red, c.alpha};
            for (int ch = 0; ch < 4; ++ch) {
                const float e = std::fabs(gpu[i * 4 + ch] - cpu_ch[ch]);
                if (e > max_err) max_err = e;
            }
        }
        const float kEps = 1e-4f;
        std::printf("  expanded %dx%d (r=%d): max |gpu-cpu| = %.3g %s\n", DW, DH, r, max_err,
                    max_err <= kEps ? "OK" : "FAIL");
        std::printf("%s\n", max_err <= kEps ? "PASSED" : "FAILED");
        return max_err <= kEps ? 0 : 1;
    }
}
