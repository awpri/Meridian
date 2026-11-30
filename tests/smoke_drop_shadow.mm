// smoke_drop_shadow: compiles drop_shadow's exact embedded kernel source on the
// local Metal device, runs the 4-dispatch pipeline (matte, shared blur H/V with
// the offset folded into origins, composite) over an EXPANDED output rect, and
// compares against mrd::DropShadowRender.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "kernels_metal.h"  // build-generated for drop_shadow
#include "mrd/blur.h"
#include "mrd/dropshadow.h"
#include "mrd_kernel_values.h"

namespace {

float Pattern(int x, int y, int c) {
    // Transparent field with an opaque block, so the shadow has a subject.
    const bool block = (x >= 6 && x < 16 && y >= 3 && y < 8);
    if (c == 3) return block ? 1.f : 0.f;
    return block ? (float)((x * 5 + y * 9 + c * 13) % 71) / 70.f : 0.f;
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
        id<MTLFunction> f_matte = [lib newFunctionWithName:@"MrdShadowMatte"];
        id<MTLFunction> f_blur = [lib newFunctionWithName:@"MrdBlurPass"];
        id<MTLFunction> f_comp = [lib newFunctionWithName:@"MrdShadowComp"];
        if (!f_matte || !f_blur || !f_comp) {
            std::printf("FAIL: kernel functions missing\n");
            return 1;
        }
        NSError* perr = nil;
        id<MTLComputePipelineState> p_matte = [dev newComputePipelineStateWithFunction:f_matte error:&perr];
        id<MTLComputePipelineState> p_blur = [dev newComputePipelineStateWithFunction:f_blur error:&perr];
        id<MTLComputePipelineState> p_comp = [dev newComputePipelineStateWithFunction:f_comp error:&perr];
        if (!p_matte || !p_blur || !p_comp) {
            std::printf("FAIL: pipeline state\n");
            return 1;
        }
        id<MTLCommandQueue> queue = [dev newCommandQueue];
        std::printf("smoke_drop_shadow: kernels compiled on %s\n", [[dev name] UTF8String]);

        const int W = 25, H = 11;
        const int dx = 5, dy = 3;
        const float softness = 4.f, opacity = 0.7f;
        const int r = mrd::BlurSupportRadius(softness, mrd::BlurFilter::Gauss);  // 6
        const int px = dx + r, py = dy + r;       // pad = |offset| + radius
        const int DW = W + 2 * px, DH = H + 2 * py;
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
        mrd::DropShadowArgs args;
        args.offset_x = dx;
        args.offset_y = dy;
        args.softness_x = args.softness_y = softness;
        args.opacity = opacity;
        args.origin_x = -px;
        args.origin_y = -py;
        mrd::DropShadowRender(
            mrd::ConstView<mrd::PxF>{cpu_src.data(), W, H, (std::ptrdiff_t)(W * sizeof(mrd::PxF))},
            mrd::View<mrd::PxF>{cpu_dst.data(), DW, DH, (std::ptrdiff_t)(DW * sizeof(mrd::PxF))},
            args);

        id<MTLBuffer> b_src = [dev newBufferWithBytes:src.data()
                                               length:src.size() * sizeof(float)
                                              options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_matte = [dev newBufferWithLength:(NSUInteger)W * H * 16
                                                 options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_inter = [dev newBufferWithLength:(NSUInteger)DW * interH * 16
                                                 options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_sh = [dev newBufferWithLength:(NSUInteger)DW * DH * 16
                                              options:MTLResourceStorageModeShared];
        id<MTLBuffer> b_dst = [dev newBufferWithLength:(NSUInteger)DW * DH * 16
                                               options:MTLResourceStorageModeShared];

        const int box = -px - dx, boy = -py - dy;  // blur origins with offset folded in
        mrd::MrdShadowMatteValues mv = {W, W, 0, W, H};
        mrd::MrdBlurPassValues hp = {W, DW, 0, W, H, DW, interH, box, boy - r, 1, r,
                                     (int)mrd::BlurFilter::Gauss, (int)mrd::EdgeMode::Transparent,
                                     softness, box, W};
        mrd::MrdBlurPassValues vp = {DW, DW, 0, DW, interH, DW, DH, 0, r, 0, r,
                                     (int)mrd::BlurFilter::Gauss, (int)mrd::EdgeMode::Transparent,
                                     softness, boy, H};
        mrd::MrdShadowCompValues cp = {W, DW, DW, 0, DW, DH, -px, -py, W, H, opacity, 0};

        id<MTLCommandBuffer> cmd = [queue commandBuffer];
        id<MTLComputeCommandEncoder> enc = [cmd computeCommandEncoder];
        MTLSize tpg = MTLSizeMake([p_blur threadExecutionWidth], 16, 1);

        [enc setComputePipelineState:p_matte];
        [enc setBuffer:b_src offset:0 atIndex:0];
        [enc setBuffer:b_matte offset:0 atIndex:1];
        [enc setBytes:&mv length:sizeof(mv) atIndex:2];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(W, tpg.width), DivUp(H, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc setComputePipelineState:p_blur];
        [enc setBuffer:b_matte offset:0 atIndex:0];
        [enc setBuffer:b_inter offset:0 atIndex:1];
        [enc setBytes:&hp length:sizeof(hp) atIndex:2];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(DW, tpg.width), DivUp(interH, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc setBuffer:b_inter offset:0 atIndex:0];
        [enc setBuffer:b_sh offset:0 atIndex:1];
        [enc setBytes:&vp length:sizeof(vp) atIndex:2];
        [enc dispatchThreadgroups:MTLSizeMake(DivUp(DW, tpg.width), DivUp(DH, tpg.height), 1)
            threadsPerThreadgroup:tpg];

        [enc setComputePipelineState:p_comp];
        [enc setBuffer:b_src offset:0 atIndex:0];
        [enc setBuffer:b_sh offset:0 atIndex:1];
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
        std::printf("  offset=(%d,%d) soft=%.1f expanded %dx%d: max |gpu-cpu| = %.3g %s\n",
                    dx, dy, softness, DW, DH, max_err, max_err <= kEps ? "OK" : "FAIL");
        std::printf("%s\n", max_err <= kEps ? "PASSED" : "FAILED");
        return max_err <= kEps ? 0 : 1;
    }
}
